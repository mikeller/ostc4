/* Host test of the BNO08x probe of the RTE (Small_CPU/Src/bnoProbe.c) and of the helpers of Small_CPU/Src/i2c.c, on a mock of the HAL I2C layer.
 * The sources are included, not linked, so that the test can look at their static state (the error counter of i2c.c, the state of the probe).
 * Build and run: make -C tests/bnoProbe */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mock_hal.h"
#include "../../Small_CPU/Src/i2c.c"
#include "../../Small_CPU/Src/bnoProbe.c"

SGlobal global;
static uint8_t gpioVersion;

uint8_t GPIO_GetVersion(void)
{
	return gpioVersion;
}

/* ---- framework ---- */

static unsigned checks;
static unsigned failures;
static const char *currentTest = "";

static void check(int ok, const char *expression, int line)
{
	checks++;
	if (!ok) {
		failures++;
		printf("  FAIL %s: %s (line %d)\n", currentTest, expression, line);
	}
}

static void check_eq(long long a, long long b, const char *expression, int line)
{
	checks++;
	if (a != b) {
		failures++;
		printf("  FAIL %s: %s (%lld != %lld, line %d)\n", currentTest, expression, a, b, line);
	}
}

#define CHECK(cond) check(cond, #cond, __LINE__)
#define CHECK_EQ(a, b) check_eq(a, b, #a " == " #b, __LINE__)

/* ---- model of the main CPU: collects the record of every frame ---- */

static SBnoProbeInfo mainInfo;
static unsigned maxStepMs;				/* longest step of a test, simulated bus time */
static unsigned maxBusCallsPerStep;
static unsigned stepsDone;
static unsigned scanSteps;
static unsigned corruptRecords;			/* 0: no record is corrupted, n: one in n */
static unsigned corruptState;
static unsigned corruptedRecords;
static unsigned maxScanStepMs;

static void setup(const char *name)
{
	currentTest = name;
	mock_reset();
	mock.tick = 100000;
	memset(&global, 0, sizeof(global));
	global.mode = MODE_SURFACE;
	global.I2C_SystemStatus = HAL_OK;
	memset(&I2cHandle, 0, sizeof(I2cHandle));
	I2cHandle.State = HAL_I2C_STATE_READY;
	I2cHandle.Lock = HAL_UNLOCKED;
	i2c_errors = 0;
	memset(&bnoProbe, 0, sizeof(bnoProbe));
	bnoProbe.armed = 1;
	gpioVersion = 1;
	memset(&mainInfo, 0, sizeof(mainInfo));
	maxStepMs = 0;
	maxBusCallsPerStep = 0;
	stepsDone = 0;
	scanSteps = 0;
	maxScanStepMs = 0;
	corruptRecords = 0;
	corruptState = 12345;
	corruptedRecords = 0;
	printf("%s\n", name);
}

static unsigned busCalls(void)
{
	return mock.counts['R'] + mock.counts['W'] + mock.counts['r'];
}

/* one cycle of 100 ms of the surface mode: the step of the probe, then the frame is sent to the main CPU */
static void cycle(void)
{
	uint8_t rec[BNO_PROBE_REC_SIZE];
	unsigned before = busCalls();
	unsigned recoveryBefore = mock.counts['D'];
	unsigned stage1Calls = mock.counts['R'] + mock.counts['W'] + mock.counts['r'];
	unsigned scanProbedBefore = bnoProbe.scan.next;
	HAL_StatusTypeDef statusBefore = global.I2C_SystemStatus;
	unsigned errorsBefore = i2c_errors;

	unsigned scanBefore = mock.counts['Q'];
	int scanStep = BnoProbe_GetScanState() == BNO_SCAN_RUNNING && !BnoProbe_IsRunning();

	mock_advance(100);
	mock.busMs = 0;
	mock.scanPhase = scanStep;				/* the accesses of the scan are counted apart from those of the probe of the BNO08x */
	BnoProbe_Step();
	mock.scanPhase = 0;
	stepsDone++;
	if (scanStep) {
		scanSteps++;
		if (mock.busMs > maxScanStepMs)
			maxScanStepMs = mock.busMs;
		CHECK(mock.counts['Q'] - scanBefore <= BNO_SCAN_PER_STEP);
		CHECK_EQ(mock.counts['R'] + mock.counts['W'] + mock.counts['r'], stage1Calls);		/* the step of the scan did not use the calls of the probe */
		if (BnoProbe_GetScanState() == BNO_SCAN_ABORTED)
			CHECK_EQ(mock.counts['Q'], scanBefore);		/* a step which stops the scan does not touch the bus */
		else if (mock.counts['D'] == recoveryBefore)
			CHECK_EQ(mock.counts['Q'] - scanBefore, BNO_SCAN_PER_STEP < BNO_SCAN_ADDR_CNT - scanProbedBefore ? BNO_SCAN_PER_STEP : BNO_SCAN_ADDR_CNT - scanProbedBefore);
	} else {
		CHECK_EQ(mock.counts['Q'], scanBefore);		/* the scan only runs in its own steps */
		if (mock.busMs > maxStepMs)
			maxStepMs = mock.busMs;
		if (mock.counts['D'] == recoveryBefore)		/* a step with the reset of the bus has the failed call and no more */
			CHECK(busCalls() - before <= 1);
		if (busCalls() - before > maxBusCallsPerStep)
			maxBusCallsPerStep = busCalls() - before;
	}
	CHECK_EQ(mock.counts['X'], 0);			/* the scan never sends a data byte */
	CHECK_EQ(mock.counts['y'], 0);			/* and never reads */
	BnoProbeRecord_Get(&global.dataSendToMaster, rec);
	if (corruptRecords) {						/* a record which was read while the RTE wrote it: one bit is wrong */
		corruptState = corruptState * 1103515245u + 12345u;
		if ((corruptState >> 16) % corruptRecords == 0) {
			unsigned bit = (corruptState >> 8) % (BNO_PROBE_REC_SIZE * 8u);

			rec[bit / 8u] ^= (uint8_t)(1u << (bit % 8u));
			corruptedRecords++;
			CHECK(!BnoProbeRecord_IsValid(rec));
		}
	}
	BnoProbeInfo_Collect(&mainInfo, rec);
	if (mock.counts['D'] == recoveryBefore) {	/* only the reset of the bus (MX_I2C1_Init()) changes the status */
		CHECK_EQ(global.I2C_SystemStatus, statusBefore);
		CHECK_EQ(i2c_errors, errorsBefore);
	}
}

/* a frame from the main CPU with the request, 100 ms after the last cycle */
static void request(void)
{
	BnoProbe_Request();
}

static unsigned run_probe(void)
{
	unsigned steps = 0;

	request();
	while (BnoProbe_IsRunning() && steps < 50) {
		cycle();
		steps++;
	}
	return steps;
}

/* the main CPU sees all records after one more turn */
static void settle_records(void)
{
	for (unsigned i = 0; i < BNO_REC_CNT; i++)
		cycle();
}

/* ---- packets ---- */

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static void queue_advertisement(void)
{
	uint8_t p[32] = {0x1C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x04, 0x00, 0x00, 0x00, 0x80, 0x01, 'S', 'H', 'T', 'P'};	/* length 28, channel 0 */

	mock_queue_packet(p, sizeof(p));
}

static void queue_reset_complete(void)
{
	uint8_t p[5] = {0x05, 0x00, 0x01, 0x00, 0x01};

	mock_queue_packet(p, sizeof(p));
}

static void queue_init_response(void)
{
	uint8_t p[20] = {0x14, 0x00, 0x02, 0x00, 0xF1, 0x00, 0x84, 0x00, 0x00};

	mock_queue_packet(p, sizeof(p));
}

static void queue_product_id(uint8_t major, uint8_t minor, uint32_t part, uint32_t build, uint8_t resetCause)
{
	uint8_t p[20] = {0x14, 0x00, 0x02, 0x01, 0xF8, resetCause, major, minor};

	put_le32(&p[8], part);
	put_le32(&p[12], build);
	p[16] = 0x07;		/* patch */
	mock_queue_packet(p, sizeof(p));
}

/* ---- checks which hold for every probe ---- */

/* only the requests of the probe were sent to the addresses of the BNO08x, and nothing to any other address */
static void check_traffic(int expectGpio)
{
	static const uint8_t request[6] = {0x06, 0x00, 0x02, 0x00, 0xF9, 0x00};
	unsigned writes = 0;
	int ack4aSeen = 0;

	for (unsigned i = 0; i < mock.numLog; i++) {
		const MockEvent *e = &mock.log[i];

		switch (e->type) {
		case 'R':
			CHECK(e->addr == 0x94 || e->addr == 0x96);
			if (e->addr == 0x94)
				ack4aSeen = 1;
			else
				CHECK(ack4aSeen);			/* 0x96 only after 0x94 */
			break;
		case 'W':
			if (e->addr == 0x94 || e->addr == 0x96) {	/* the accesses of the compass and the pressure sensor by the test are not those of the probe */
				writes++;
				CHECK_EQ(e->size, 6);
				CHECK(memcmp(e->data, request, 6) == 0);
			}
			break;
		case 'r':
			if (e->addr == 0x94 || e->addr == 0x96)
				CHECK_EQ(e->size, BNO_SHTP_READ_SIZE);
			break;
		default:
			break;
		}
	}
	CHECK(writes <= 1);
	if (!expectGpio)
		CHECK_EQ(mock.counts['G'], 0);			/* no GPIO is ever written */
	CHECK_EQ(mock.gpioWritesOtherThanScl, 0);
}

/* the bus is as the compass and the pressure sensor expect it: the status and the error counter are as before, and their kind of access works */
static void check_bus_ok(void)
{
	uint8_t data[3];

	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);
	CHECK_EQ(I2C_Master_Receive(DEVICE_PRESSURE_MS5837, data, sizeof(data)), HAL_OK);
	CHECK_EQ(I2C_Master_Transmit(DEVICE_COMPASS_303AGR, data, 1), HAL_OK);
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);
	CHECK_EQ(I2cHandle.State, HAL_I2C_STATE_READY);
	CHECK_EQ(I2cHandle.Lock, HAL_UNLOCKED);
}

/* ---- tests ---- */

static void t_no_ack(void)
{
	setup("no ACK at 0x4A and 0x4B");
	CHECK_EQ(run_probe(), 2);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);
	CHECK_EQ(mock.counts['R'], 2);
	CHECK_EQ(mock.counts['W'], 0);
	CHECK_EQ(mock.counts['r'], 0);
	CHECK_EQ(mock.counts['D'], 0);			/* a NACK is not a fault: no recovery */
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_NO_ACK);
	CHECK_EQ(mainInfo.flags & (BNO_FLAG_ACK_4A | BNO_FLAG_ACK_4B), 0);
	check_traffic(0);
	check_bus_ok();
}

static void t_ack4a_no_shtp(void)
{
	setup("ACK at 0x4A, no valid SHTP data (zeros)");
	mock.ready[0] = MOCK_ACK;
	mock.idleByte = 0x00;
	CHECK_EQ(run_probe(), 1 + 1 + BNO_PROBE_MAX_READS);		/* address, write, reads */
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4A_NO_SHTP);
	CHECK_EQ(mock.counts['R'], 1);			/* 0x4B is not tried after an acknowledge of 0x4A */
	CHECK_EQ(mock.counts['W'], 1);
	CHECK_EQ(mock.counts['r'], BNO_PROBE_MAX_READS);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_ACK_4A_NO_SHTP);
	CHECK(mainInfo.flags & BNO_FLAG_ACK_4A);
	CHECK(!(mainInfo.flags & BNO_FLAG_ACK_4B));
	CHECK_EQ(mainInfo.lastKind, BNO_KIND_INVALID);
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_NONE);
	CHECK_EQ(mainInfo.reads, BNO_PROBE_MAX_READS);
	check_traffic(0);
	check_bus_ok();
}

static void t_ack4b_no_shtp(void)
{
	setup("ACK at 0x4B only, nobody drives the bus (0xFF)");
	mock.ready[1] = MOCK_ACK;
	mock.idleByte = 0xFF;
	CHECK_EQ(run_probe(), 2 + 1 + BNO_PROBE_MAX_READS);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4B_NO_SHTP);
	CHECK_EQ(mock.counts['R'], 2);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_ACK_4B_NO_SHTP);
	CHECK(mainInfo.flags & BNO_FLAG_ACK_4B);
	CHECK(!(mainInfo.flags & BNO_FLAG_ACK_4A));
	CHECK_EQ(mainInfo.lastRaw[0], 0xFF);
	check_traffic(0);
	check_bus_ok();
}

static void t_write_nack(void)
{
	setup("ACK of the address, the request is not accepted");
	mock.ready[0] = MOCK_ACK;
	mock.write = MOCK_NACK;
	CHECK_EQ(run_probe(), 2);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4A_NO_SHTP);
	CHECK_EQ(mock.counts['r'], 0);
	CHECK_EQ(mock.counts['D'], 0);
	check_traffic(0);
	check_bus_ok();
}

static void t_advertisement(void)
{
	setup("valid advertisement at 0x4B, no product ID");
	mock.ready[1] = MOCK_ACK;
	queue_advertisement();
	queue_reset_complete();
	CHECK_EQ(run_probe(), 2 + 1 + BNO_PROBE_MAX_READS);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ADVERTISEMENT);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_ADVERTISEMENT);
	CHECK(mainInfo.flags & BNO_FLAG_ACK_4B);
	CHECK(mainInfo.flags & BNO_FLAG_ADVERTISEMENT);
	CHECK(mainInfo.flags & BNO_FLAG_RESET_COMPLETE);
	CHECK(!(mainInfo.flags & BNO_FLAG_PRODUCT_ID));
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_ADVERTISEMENT);
	CHECK_EQ(mainInfo.firstRead, 1);
	CHECK_EQ(mainInfo.firstRaw[0], 0x1C);
	CHECK_EQ(mainInfo.firstRaw[2], 0x00);
	CHECK_EQ(mainInfo.firstRaw[5], 0x01);
	CHECK_EQ(mainInfo.firstRaw[11], 0x01);
	CHECK_EQ(mainInfo.lastKind, BNO_KIND_INVALID);			/* the last read returned nothing */
	CHECK_EQ(mainInfo.lastRead, BNO_PROBE_MAX_READS);
	check_traffic(0);
	check_bus_ok();
}

static void t_product_id(void)
{
	setup("advertisement, reset complete, initialize response, product ID: no read after the product ID");
	mock.ready[0] = MOCK_ACK;
	queue_advertisement();
	queue_reset_complete();
	queue_init_response();
	queue_product_id(3, 2, 10004563u, 123456u, 4);
	queue_advertisement();		/* must not be read */
	CHECK_EQ(run_probe(), 1 + 1 + 4);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mock.counts['r'], 4);
	CHECK_EQ(mock.nextPacket, 4);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mainInfo.flags, BNO_FLAG_ACK_4A | BNO_FLAG_ADVERTISEMENT | BNO_FLAG_RESET_COMPLETE | BNO_FLAG_INIT_RESPONSE | BNO_FLAG_PRODUCT_ID);
	CHECK_EQ(mainInfo.swMajor, 3);
	CHECK_EQ(mainInfo.swMinor, 2);
	CHECK_EQ(mainInfo.partNumber, 10004563u);
	CHECK_EQ(mainInfo.buildNumber, 123456u);
	CHECK_EQ(mainInfo.resetCause, 4);
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_ADVERTISEMENT);
	CHECK_EQ(mainInfo.lastKind, BNO_KIND_PRODUCT_ID);
	CHECK_EQ(mainInfo.lastRead, 4);
	CHECK_EQ(mainInfo.lastRaw[0], 0x14);
	CHECK_EQ(mainInfo.lastRaw[2], 0x02);
	CHECK_EQ(mainInfo.lastRaw[4], 0xF8);
	CHECK_EQ(mainInfo.lastRaw[6], 3);
	CHECK_EQ(mainInfo.recordsSeen, (1u << BNO_REC_CNT) - 1u);
	check_traffic(0);
	check_bus_ok();
}

/* an advertisement of 276 bytes is read in pieces of 128 bytes: the first read has the header of the packet, the next ones have a header with the continuation bit
 * and the length of what is left, with the header */
static void queue_fragmented_advertisement(void)
{
	uint8_t p[128];

	memset(p, 0xAD, sizeof(p));
	p[0] = 0x14;				/* 0x0114 = 276 */
	p[1] = 0x01;
	p[2] = 0x00;
	p[3] = 0x00;
	p[4] = 0x00;				/* response 0: advertisement */
	mock_queue_packet(p, sizeof(p));
	memset(p, 0xAE, sizeof(p));
	p[0] = 0x90;				/* 276 - 124 = 152 left, with the continuation bit: 0x8098 */
	p[1] = 0x80;
	p[2] = 0x00;
	p[3] = 0x01;
	mock_queue_packet(p, sizeof(p));
	memset(p, 0xAF, sizeof(p));
	p[0] = 0x24;				/* 152 - 124 = 28 left + header = 32 */
	p[1] = 0x80;
	p[2] = 0x00;
	p[3] = 0x02;
	mock_queue_packet(p, 32);
}

static void t_fragmented(void)
{
	setup("an advertisement in three reads, then the product ID: the continuations are read and ignored");
	mock.ready[0] = MOCK_ACK;
	queue_fragmented_advertisement();
	queue_reset_complete();
	queue_init_response();
	queue_product_id(3, 2, 10004563u, 4242u, 1);
	CHECK_EQ(run_probe(), 1 + 1 + 6);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mock.counts['r'], 6);
	settle_records();
	CHECK(mainInfo.flags & BNO_FLAG_CONTINUATION);
	CHECK(mainInfo.flags & BNO_FLAG_ADVERTISEMENT);
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_ADVERTISEMENT);
	CHECK_EQ(mainInfo.partNumber, 10004563u);
	CHECK_EQ(mainInfo.buildNumber, 4242u);
	check_traffic(0);
	check_bus_ok();

	setup("an advertisement which does not end within the reads: result advertisement");
	mock.ready[0] = MOCK_ACK;
	for (unsigned i = 0; i < 4; i++)					/* 12 reads of 128 bytes are queued, 10 are read */
		queue_fragmented_advertisement();
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ADVERTISEMENT);
	CHECK_EQ(mock.counts['r'], BNO_PROBE_MAX_READS);
	check_traffic(0);
	check_bus_ok();
}

static void queue_error_list(uint8_t error)
{
	uint8_t p[6] = {0x06, 0x00, 0x00, 0x01, 0x01, 0x00};		/* length 6, channel 0, response 1 (error list) */

	p[5] = error;
	mock_queue_packet(p, sizeof(p));
}

static void t_error_list(void)
{
	setup("only an error list: SHTP seen, no advertisement");
	mock.ready[0] = MOCK_ACK;
	queue_error_list(11);
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_SHTP_OTHER);
	settle_records();
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_ERROR_LIST);
	CHECK_EQ(mainInfo.firstRaw[4], 0x01);
	CHECK_EQ(mainInfo.firstRaw[5], 11);			/* error 11: write before the advertisement was read, can be read from the raw bytes */
	CHECK(mainInfo.flags & BNO_FLAG_OTHER_SHTP);
	CHECK(!(mainInfo.flags & BNO_FLAG_ADVERTISEMENT));
	check_traffic(0);

	setup("advertisement, then an error list and no product ID: the hub did not accept the request");
	mock.ready[0] = MOCK_ACK;
	queue_fragmented_advertisement();
	queue_reset_complete();
	queue_init_response();
	queue_error_list(11);
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ADVERTISEMENT);
	settle_records();
	CHECK(mainInfo.flags & BNO_FLAG_OTHER_SHTP);
	CHECK(!(mainInfo.flags & BNO_FLAG_PRODUCT_ID));
	check_traffic(0);
	check_bus_ok();
}

static void t_product_id_first(void)
{
	setup("product ID in the first read stops at once");
	mock.ready[1] = MOCK_ACK;
	queue_product_id(5, 1, 0x00989D18u, 7u, 0);
	CHECK_EQ(run_probe(), 2 + 1 + 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mock.counts['r'], 1);
	settle_records();
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_PRODUCT_ID);
	CHECK_EQ(mainInfo.partNumber, 0x00989D18u);
	CHECK_EQ(mainInfo.buildNumber, 7u);
	check_traffic(0);
	check_bus_ok();
}

static void t_continuation(void)
{
	uint8_t cont[8] = {0x14, 0x80, 0x02, 0x00, 0xF8, 0x01, 0x09, 0x09};		/* continuation of a packet: looks like a product ID but is ignored */

	setup("continuation packets are ignored");
	mock.ready[0] = MOCK_ACK;
	mock_queue_packet(cont, sizeof(cont));
	CHECK_EQ(run_probe(), 1 + 1 + BNO_PROBE_MAX_READS);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_SHTP_OTHER);
	settle_records();
	CHECK(mainInfo.flags & BNO_FLAG_CONTINUATION);
	CHECK(!(mainInfo.flags & BNO_FLAG_PRODUCT_ID));
	CHECK(!(mainInfo.flags & BNO_FLAG_ADVERTISEMENT));
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_CONTINUATION);
	check_traffic(0);

	setup("continuation packet followed by the product ID");
	mock.ready[0] = MOCK_ACK;
	mock_queue_packet(cont, sizeof(cont));
	queue_product_id(4, 0, 1u, 2u, 0);
	CHECK_EQ(run_probe(), 1 + 1 + 2);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	check_traffic(0);
	check_bus_ok();
}

static void t_garbage(void)
{
	uint8_t shortLength[8] = {0x03, 0x00, 0x02, 0x00, 0xF8, 0, 0, 0};
	uint8_t badChannel[8] = {0x14, 0x00, 0x09, 0x00, 0xF8, 0, 0, 0};
	uint8_t hugeLength[8] = {0xFE, 0x7F, 0x02, 0x00, 0xF8, 0, 0, 0};
	uint8_t shortProductId[20] = {0x0A, 0x00, 0x02, 0x00, 0xF8, 1, 3, 2, 0, 0};	/* length 10: too short for a product ID */
	uint8_t random[36] = {0xA5, 0x3C, 0x91, 0x7E, 0x10, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};

	setup("garbage is not SHTP");
	mock.ready[0] = MOCK_ACK;
	mock_queue_packet(shortLength, sizeof(shortLength));
	mock_queue_packet(badChannel, sizeof(badChannel));
	mock_queue_packet(hugeLength, sizeof(hugeLength));
	mock_queue_packet(random, sizeof(random));
	mock.idleByte = 0xFF;
	CHECK_EQ(run_probe(), 1 + 1 + BNO_PROBE_MAX_READS);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4A_NO_SHTP);
	settle_records();
	CHECK_EQ(mainInfo.flags & ~BNO_FLAG_ACK_4A, 0);
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_NONE);
	CHECK_EQ(mainInfo.lastKind, BNO_KIND_INVALID);
	check_traffic(0);

	setup("0xFFFF as length and zero length are no packets");
	mock.ready[1] = MOCK_ACK;
	mock.idleByte = 0xFF;
	CHECK_EQ(run_probe(), 2 + 1 + BNO_PROBE_MAX_READS);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4B_NO_SHTP);
	CHECK_EQ(mainInfo.flags & BNO_FLAG_CONTINUATION, 0);		/* 0xFFFF has the continuation bit set, but is not a header */
	check_traffic(0);

	setup("short product ID is not parsed");
	mock.ready[0] = MOCK_ACK;
	mock_queue_packet(shortProductId, sizeof(shortProductId));
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_SHTP_OTHER);
	settle_records();
	CHECK_EQ(mainInfo.flags & BNO_FLAG_PRODUCT_ID, 0);
	check_traffic(0);
	check_bus_ok();
}

static void t_slow_reads(void)
{
	setup("slow reads: the reads stop after 150 ms on the bus");
	mock.ready[0] = MOCK_ACK;
	mock.readDurationMs = 40;
	mock.idleByte = 0x00;
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4A_NO_SHTP);
	CHECK_EQ(mock.counts['r'], 4);				/* 4 x 40 ms >= 150 ms, after 3 x 40 ms it was less */
	check_traffic(0);
	check_bus_ok();
}

static void t_fault(MockOutcome *where, MockOutcome what, const char *name, unsigned expectedLocked)
{
	(void)expectedLocked;
	setup(name);
	mock.ready[0] = MOCK_ACK;
	queue_advertisement();
	*where = what;
	run_probe();
}

static void t_faults(void)
{
	uint8_t data[3];

	t_fault(&mock.ready[0], MOCK_TIMEOUT_LOCKED, "time out of IsDeviceReady (handle left locked) at 0x4A", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK(BnoProbe_IsLocked());
	CHECK_EQ(mock.counts['D'], 2);				/* TestAndClear and the deinit of the recovery */
	CHECK_EQ(mock.counts['I'], 1);
	CHECK_EQ(mock.counts['W'] + mock.counts['r'], 0);
	CHECK_EQ(I2C_Master_Receive(DEVICE_PRESSURE_MS5837, data, sizeof(data)), HAL_OK);		/* the compass and the pressure sensor find a clean handle */
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);
	check_traffic(0);
	check_bus_ok();

	setup("without the recovery the handle would stay unusable (model check)");
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_FAULT);
	CHECK_EQ(I2cHandle.State, HAL_I2C_STATE_BUSY);
	CHECK_EQ(I2C_Master_Receive(DEVICE_PRESSURE_MS5837, data, sizeof(data)), HAL_BUSY);
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x96), I2C_PROBE_FAULT);

	t_fault(&mock.ready[0], MOCK_BUSY, "HAL_BUSY of IsDeviceReady at 0x4A", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK(BnoProbe_IsLocked());
	CHECK_EQ(mock.counts['I'], 1);
	check_traffic(0);
	check_bus_ok();

	setup("time out of IsDeviceReady at 0x4B after a NACK at 0x4A");
	mock.ready[0] = MOCK_NACK;
	mock.ready[1] = MOCK_TIMEOUT_LOCKED;
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK_EQ(mock.counts['R'], 2);
	check_traffic(0);
	check_bus_ok();

	t_fault(&mock.write, MOCK_TIMEOUT, "time out of the write", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK_EQ(mock.counts['r'], 0);
	CHECK_EQ(mock.counts['I'], 1);
	check_traffic(0);
	check_bus_ok();

	t_fault(&mock.write, MOCK_BUSY, "HAL_BUSY of the write", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	check_traffic(0);
	check_bus_ok();

	t_fault(&mock.read[1], MOCK_TIMEOUT, "time out of the second read", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK_EQ(mock.counts['r'], 2);
	CHECK_EQ(mock.counts['I'], 1);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_BUS_FAULT);
	CHECK(mainInfo.flags & BNO_FLAG_ADVERTISEMENT);		/* what was seen before is kept */
	check_traffic(0);
	check_bus_ok();

	t_fault(&mock.read[0], MOCK_BUSY, "HAL_BUSY of the first read", 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	check_traffic(0);
	check_bus_ok();
}

static void t_no_probe_after_fault(void)
{
	unsigned calls;

	t_fault(&mock.ready[0], MOCK_TIMEOUT_LOCKED, "no probe after a bus fault until the RTE is restarted", 1);
	CHECK(BnoProbe_IsLocked());
	calls = busCalls();
	for (unsigned i = 0; i < 40; i++) {
		mock_advance(1000);
		request();
		cycle();
		CHECK(!BnoProbe_IsRunning());
	}
	CHECK_EQ(busCalls(), calls);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK_EQ(mock.counts['D'], 2);
	check_traffic(0);
	check_bus_ok();
}

static void t_recovery_fails(void)
{
	setup("the recovery fails: the status is as MX_I2C1_Init() sets it, the scheduler recovers, the probe is locked");
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	mock.initResult = HAL_ERROR;
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK(BnoProbe_IsLocked());
	CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);		/* what the existing recovery does: the 1 s function of the scheduler repairs it */
	CHECK_EQ(mock.counts['I'], 1);
	CHECK_EQ(i2c_errors, 0);

	/* what the scheduler does once a second when the status is not OK */
	mock.initResult = HAL_OK;
	MX_I2C1_TestAndClear();
	I2C_DeInit();
	MX_I2C1_Init();
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);

	for (unsigned i = 0; i < 10; i++) {
		mock_advance(5000);
		request();
		cycle();
	}
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(mock.counts['r'], 0);
	check_traffic(0);
	check_bus_ok();
}

static void t_recovery_sda_stuck(void)
{
	setup("SDA stuck low: the recovery is bounded and writes only the clock of the bus");
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	mock.sda = GPIO_PIN_RESET;
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK(mock.counts['G'] > 0);
	CHECK(mock.counts['G'] <= 2 * 20 * 4);				/* 20 clocks, 4 rounds, 2 writes per clock */
	CHECK_EQ(mock.gpioWritesOtherThanScl, 0);
	CHECK(mock.counts['T'] <= 2 * 20 * 4);				/* HAL_Delay(1) twice per clock: at most 160 ms */
	CHECK_EQ(mock.counts['I'], 1);
	CHECK_EQ(mock.counts['r'] + mock.counts['W'], 0);
	mock.sda = GPIO_PIN_SET;
	check_traffic(1);
}

static void t_abort(int mode, const char *name)
{
	setup(name);
	mock.ready[0] = MOCK_ACK;
	queue_advertisement();
	request();
	cycle();									/* address */
	cycle();									/* write */
	CHECK(BnoProbe_IsRunning());
	global.mode = mode;
	{
		unsigned calls = busCalls();

		cycle();
		CHECK_EQ(busCalls(), calls);			/* no access of the bus after the mode changed */
	}
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ABORTED);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_ABORTED);
	check_traffic(0);
	check_bus_ok();
}

static void t_aborts(void)
{
	t_abort(MODE_CALIB, "aborted by the compass calibration");
	t_abort(MODE_DIVE, "aborted by the dive mode");
	t_abort(MODE_SLEEP, "aborted by the sleep mode");

	setup("sleep during the probe: the surface mode starts again, the probe does not go on");
	mock.ready[0] = MOCK_ACK;
	request();
	cycle();
	global.mode = MODE_SLEEP;					/* the surface mode loop ends, no more steps */
	global.mode = MODE_SURFACE;					/* back from the sleep mode: scheduleSurfaceMode() calls BnoProbe_Abort() first */
	BnoProbe_Abort();
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ABORTED);
	for (unsigned i = 0; i < 5; i++) {
		unsigned calls = busCalls();

		request();
		cycle();
		CHECK_EQ(busCalls(), calls);			/* the same request goes on while the page is shown: no new probe */
	}
	check_traffic(0);

	setup("aborted if the I2C bus of the RTE is not OK");
	mock.ready[0] = MOCK_ACK;
	request();
	cycle();
	global.I2C_SystemStatus = HAL_ERROR; {	/* a failed read of the pressure sensor, the scheduler repairs it */
		unsigned calls = busCalls();

		cycle();
		CHECK_EQ(busCalls(), calls);
	}
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ABORTED);
	CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);	/* not changed by the probe */
	CHECK_EQ(i2c_errors, 0);
}

static void t_requests_outside_surface(void)
{
	setup("requests in the dive mode, during the calibration and in the sleep mode do nothing");
	for (int mode = 0; mode <= MODE_POWERUP; mode++) {
		if (mode == MODE_SURFACE)
			continue;
		global.mode = mode;
		mock_advance(10000);
		request();
		cycle();
		CHECK(!BnoProbe_IsRunning());
		CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NOT_PROBED);
	}
	CHECK_EQ(busCalls(), 0);
	CHECK(bnoProbe.armed);						/* and they do not use the request */
	global.mode = MODE_SURFACE;
	request();
	CHECK(BnoProbe_IsRunning());
}

static void t_trigger_rules(void)
{
	unsigned startsBefore;

	setup("one probe per trigger, the request is repeated for 20 s while the page is shown");
	mock.ready[0] = MOCK_ACK;
	queue_product_id(3, 2, 1u, 2u, 0);
	for (unsigned i = 0; i < 200; i++) {
		request();
		cycle();
	}
	CHECK_EQ(mock.counts['W'], 1);
	CHECK_EQ(mock.counts['R'], 1);
	CHECK_EQ(mock.counts['r'], 1);
	check_traffic(0);

	setup("the request in the cycle in which the probe ended does not start another");
	mock.ready[0] = MOCK_ACK;
	queue_product_id(3, 2, 1u, 2u, 0);
	request();
	while (BnoProbe_IsRunning())
		cycle();
	request();
	CHECK(!BnoProbe_IsRunning());

	setup("left for less than 3 s: no new probe; left for 3 s: new probe");
	mock.ready[0] = MOCK_ACK;
	queue_product_id(3, 2, 1u, 2u, 0);
	for (unsigned i = 0; i < 20; i++) {
		request();
		cycle();
	}
	CHECK_EQ(mock.counts['W'], 1);
	mock.tick = bnoProbe.lastRequestTick + 2800;	/* the page is not shown (the time of the accesses of the scan is in the ticks, so they are set from the last request) */
	request();
	cycle();
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(mock.counts['W'], 1);
	mock.tick = bnoProbe.lastRequestTick + 2999;	/* the last request was 2.999 s ago: still no */
	request();
	cycle();
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_RUNNING);	/* the scan of the first probe goes on, it is not a new probe */
	mock.tick = bnoProbe.lastRequestTick + 3000;	/* page left for 3 s */
	startsBefore = mock.counts['R'];
	request();
	CHECK(BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);	/* the new probe removed the scan of the first one */
	cycle();
	CHECK_EQ(mock.counts['R'], startsBefore + 1);

	setup("a request while the probe is running does not restart it");
	mock.ready[0] = MOCK_ACK;
	request();
	cycle();
	cycle();
	CHECK(BnoProbe_IsRunning());
	mock_advance(10000);						/* even after the time for a new probe */
	request();
	CHECK_EQ(mock.counts['R'], 1);
	CHECK_EQ(mock.counts['W'], 1);
	while (BnoProbe_IsRunning())
		cycle();
	CHECK_EQ(mock.counts['W'], 1);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ACK_4A_NO_SHTP);
	check_traffic(0);
}

static void t_not_allowed(void)
{
	setup("not an OSTC 5: not allowed, no access of the bus, the request is not used up");
	gpioVersion = 0;
	mock.ready[0] = MOCK_ACK;
	request();
	cycle();
	CHECK(!BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NOT_ALLOWED);
	CHECK_EQ(busCalls(), 0);
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_NOT_ALLOWED);
	gpioVersion = 1;
	request();									/* the main CPU told the version: the next frame starts the probe */
	CHECK(BnoProbe_IsRunning());

	setup("a refused probe removes the result of the probe before");
	mock.ready[0] = MOCK_ACK;
	queue_advertisement();
	queue_product_id(3, 2, 10004563u, 4242u, 1);
	run_probe();
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mainInfo.partNumber, 10004563u);
	global.I2C_SystemStatus = HAL_ERROR;
	mock_advance(5000);
	request();
	cycle();
	CHECK_EQ(mainInfo.result, BNO_RESULT_NOT_ALLOWED);
	CHECK_EQ(mainInfo.flags, 0);
	CHECK_EQ(mainInfo.partNumber, 0);
	CHECK_EQ(mainInfo.firstKind, BNO_KIND_NONE);
	CHECK_EQ(mainInfo.lastRead, 0);
	settle_records();
	CHECK_EQ(mainInfo.partNumber, 0);
	CHECK_EQ(mainInfo.lastRead, 0);
	CHECK_EQ(mainInfo.flags, 0);

	setup("the I2C bus of the RTE is not OK: not allowed, then the probe runs when it is");
	global.I2C_SystemStatus = HAL_ERROR;
	request();
	cycle();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NOT_ALLOWED);
	CHECK_EQ(busCalls(), 0);
	CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);
	global.I2C_SystemStatus = HAL_OK;
	request();
	CHECK(BnoProbe_IsRunning());
	while (BnoProbe_IsRunning())
		cycle();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);
	check_traffic(0);
	check_bus_ok();
}

static void t_two_probes(void)
{
	setup("a second probe removes the result of the first on the main CPU");
	mock.ready[0] = MOCK_ACK;
	queue_advertisement();
	queue_product_id(3, 2, 77u, 88u, 1);
	run_probe();
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_PRODUCT_ID);
	CHECK_EQ(mainInfo.partNumber, 77u);

	mock.ready[0] = MOCK_NACK;
	mock.ready[1] = MOCK_NACK;
	mock_advance(5000);
	request();
	cycle();
	CHECK_EQ(mainInfo.result, BNO_RESULT_RUNNING);		/* the summary is the first record of a new probe */
	CHECK_EQ(mainInfo.partNumber, 0);
	CHECK_EQ(mainInfo.flags, 0);
	CHECK_EQ(mainInfo.recordsSeen, 1);
	while (BnoProbe_IsRunning())
		cycle();
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_NO_ACK);
	CHECK_EQ(mainInfo.partNumber, 0);
	CHECK_EQ(mainInfo.lastKind, BNO_KIND_NONE);
	check_traffic(0);
	check_bus_ok();
}

static void t_records(void)
{
	uint8_t rec[BNO_PROBE_REC_SIZE];
	uint8_t zero[BNO_PROBE_REC_SIZE] = {0};

	setup("records: a frame of zeros is no record, a changed record is detected, no records before the first probe");
	CHECK(!BnoProbeRecord_IsValid(zero));
	for (unsigned i = 0; i < BNO_REC_CNT; i++)
		cycle();
	CHECK_EQ(global.dataSendToMaster.bnoProbe_A[0], 0);
	CHECK_EQ(global.dataSendToMaster.bnoProbe_A[1], 0);
	CHECK_EQ(global.dataSendToMaster.data[0].bnoProbe_B[0], 0);
	CHECK_EQ(global.dataSendToMaster.data[1].bnoProbe_B[1], 0);
	CHECK_EQ(mainInfo.recordsSeen, 0);

	mock.ready[0] = MOCK_ACK;
	queue_product_id(3, 2, 10004563u, 123456u, 4);
	run_probe();
	for (unsigned n = 0; n < BNO_REC_CNT; n++) {
		cycle();
		BnoProbeRecord_Get(&global.dataSendToMaster, rec);
		CHECK(BnoProbeRecord_IsValid(rec));
		for (unsigned byte = 0; byte < BNO_PROBE_REC_SIZE; byte++) {
			for (unsigned bit = 0; bit < 8; bit++) {
				uint8_t bad[BNO_PROBE_REC_SIZE];

				memcpy(bad, rec, sizeof(bad));
				bad[byte] ^= (uint8_t)(1u << bit);
				CHECK(!BnoProbeRecord_IsValid(bad));			/* every single bit error is detected */
			}
		}
	}
	/* the other frames of the exchange are not changed */
	CHECK_EQ(offsetof(SDataExchangeSlaveToMaster, bnoProbe_A), 22);
}

/* a record as the RTE sends it */
static void make_record(uint8_t rec[BNO_PROBE_REC_SIZE], uint8_t index, uint8_t b1, uint8_t b2, uint8_t b3, uint8_t b4, uint8_t b5)
{
	rec[0] = index;
	rec[1] = b1;
	rec[2] = b2;
	rec[3] = b3;
	rec[4] = b4;
	rec[5] = b5;
	BnoProbeRecord_Seal(rec);
}

static void make_scan_records(uint8_t rec[4][BNO_PROBE_REC_SIZE], uint8_t state, uint8_t count, uint8_t probed, uint8_t generation, uint8_t fault, const uint8_t bitmap[BNO_SCAN_BITMAP_SIZE])
{
	make_record(rec[0], BNO_REC_SCAN_SUMMARY, state, count, probed, generation, fault);
	make_record(rec[1], BNO_REC_SCAN_A, bitmap[0], bitmap[1], bitmap[2], bitmap[3], bitmap[4]);
	make_record(rec[2], BNO_REC_SCAN_B, bitmap[5], bitmap[6], bitmap[7], bitmap[8], bitmap[9]);
	make_record(rec[3], BNO_REC_SCAN_C, bitmap[10], bitmap[11], bitmap[12], bitmap[13], 0);
}

static void t_scan_records(void)
{
	SBnoProbeInfo info;
	SBnoProbeInfo before;
	uint8_t rec[4][BNO_PROBE_REC_SIZE];
	uint8_t bitmap[BNO_SCAN_BITMAP_SIZE];
	uint8_t other[BNO_SCAN_BITMAP_SIZE];

	setup("scan records: the bitmap of 112 addresses in 3 records, the summary in a fourth");
	CHECK_EQ(BNO_SCAN_ADDR_CNT, BNO_SCAN_LAST_ADDR - BNO_SCAN_FIRST_ADDR + 1);
	CHECK_EQ(BNO_SCAN_BITMAP_SIZE * 8, BNO_SCAN_ADDR_CNT);
	CHECK(BNO_REC_CNT <= 16);					/* the index is 4 bits */

	/* every address is its own bit, and the transport keeps it */
	for (unsigned address = BNO_SCAN_FIRST_ADDR; address <= BNO_SCAN_LAST_ADDR; address++) {
		memset(bitmap, 0, sizeof(bitmap));
		BnoScan_SetBit(bitmap, address);
		for (unsigned other_address = 0; other_address < 128; other_address++)
			CHECK_EQ(BnoScan_GetBit(bitmap, other_address), other_address == address);
		memset(&info, 0, sizeof(info));
		make_scan_records(rec, BNO_SCAN_DONE, 1, 112, 7, 0, bitmap);
		for (unsigned i = 0; i < 4; i++)
			BnoProbeInfo_Collect(&info, rec[i]);
		CHECK_EQ(info.recordsSeen & BNO_SCAN_RECORDS_SEEN, BNO_SCAN_RECORDS_SEEN);
		CHECK(memcmp(info.scanBitmap, bitmap, sizeof(bitmap)) == 0);
	}
	/* the reserved addresses have no bit */
	memset(bitmap, 0, sizeof(bitmap));
	for (unsigned address = 0; address < 8; address++)
		BnoScan_SetBit(bitmap, address);
	for (unsigned address = 0x78; address < 256; address++)
		BnoScan_SetBit(bitmap, address);
	for (unsigned i = 0; i < sizeof(bitmap); i++)
		CHECK_EQ(bitmap[i], 0);

	memset(bitmap, 0, sizeof(bitmap));
	for (unsigned i = 0; i < sizeof(bitmap); i++)
		bitmap[i] = (uint8_t)(0xA5 + 17 * i);
	memset(&info, 0, sizeof(info));
	make_scan_records(rec, BNO_SCAN_ABORTED, 42, 77, 9, 0x5C, bitmap);
	for (unsigned i = 0; i < 4; i++)
		BnoProbeInfo_Collect(&info, rec[i]);
	CHECK_EQ(info.scanState, BNO_SCAN_ABORTED);
	CHECK_EQ(info.scanCount, 42);
	CHECK_EQ(info.scanProbed, 77);
	CHECK_EQ(info.scanGeneration, 9);
	CHECK_EQ(info.scanFaultAddress, 0x5C);
	CHECK(memcmp(info.scanBitmap, bitmap, sizeof(bitmap)) == 0);
	CHECK_EQ(info.result, 0);					/* the BNO08x part of the info is not touched */
	CHECK_EQ(info.partNumber, 0);

	/* a record which was read while the RTE wrote it is ignored, whatever bit changed */
	before = info;
	for (unsigned r = 0; r < 4; r++) {
		for (unsigned byte = 0; byte < BNO_PROBE_REC_SIZE; byte++) {
			for (unsigned bit = 0; bit < 8; bit++) {
				uint8_t bad[BNO_PROBE_REC_SIZE];

				memcpy(bad, rec[r], sizeof(bad));
				bad[byte] ^= (uint8_t)(1u << bit);
				CHECK(!BnoProbeRecord_IsValid(bad));
				BnoProbeInfo_Collect(&info, bad);
				CHECK(memcmp(&info, &before, sizeof(info)) == 0);
			}
		}
	}

	/* the same records again do no harm, and the records of the next scan replace the bitmap. A new generation removes the bitmap of the one before at once */
	for (unsigned i = 0; i < 4; i++)
		BnoProbeInfo_Collect(&info, rec[i]);
	CHECK(memcmp(&info, &before, sizeof(info)) == 0);
	memset(other, 0, sizeof(other));
	other[0] = 0x01;
	make_scan_records(rec, BNO_SCAN_RUNNING, 1, 2, 10, 0, other);
	BnoProbeInfo_Collect(&info, rec[0]);
	CHECK_EQ(info.scanGeneration, 10);
	CHECK_EQ(info.scanState, BNO_SCAN_RUNNING);
	for (unsigned i = 0; i < sizeof(bitmap); i++)
		CHECK_EQ(info.scanBitmap[i], 0);
	CHECK_EQ(info.recordsSeen & BNO_SCAN_RECORDS_SEEN, 1u << BNO_REC_SCAN_SUMMARY);	/* the bitmap is not complete until its records arrive */
	for (unsigned i = 1; i < 4; i++)
		BnoProbeInfo_Collect(&info, rec[i]);
	CHECK_EQ(info.recordsSeen & BNO_SCAN_RECORDS_SEEN, BNO_SCAN_RECORDS_SEEN);
	CHECK_EQ(info.scanBitmap[0], 1);
	CHECK_EQ(info.scanBitmap[1], 0);

	/* the generation wraps around like the counter of the RTE */
	make_scan_records(rec, BNO_SCAN_DONE, 0, 112, 0, 0, other);
	BnoProbeInfo_Collect(&info, rec[0]);
	CHECK_EQ(info.scanGeneration, 0);
	CHECK_EQ(info.scanBitmap[0], 0);

	/* the summary of a new probe of the BNO08x removes the scan too */
	make_scan_records(rec, BNO_SCAN_DONE, 5, 112, 3, 0, bitmap);
	for (unsigned i = 0; i < 4; i++)
		BnoProbeInfo_Collect(&info, rec[i]);
	make_record(rec[0], BNO_REC_SUMMARY, BNO_RESULT_RUNNING, 0, 0, 0, 0);
	BnoProbeInfo_Collect(&info, rec[0]);
	CHECK_EQ(info.scanState, BNO_SCAN_NONE);
	CHECK_EQ(info.scanCount, 0);
	CHECK_EQ(info.scanGeneration, 0);
	CHECK_EQ(info.scanBitmap[1], 0);
	CHECK_EQ(info.recordsSeen, 1);
}

static void t_scan_generation(void)
{
	setup("the generation of the scan counts the probes, also the refused ones, and the records of the RTE carry it");
	run_probe();
	settle_records();
	CHECK_EQ(mainInfo.scanGeneration, 1);
	CHECK((mainInfo.recordsSeen & BNO_SCAN_RECORDS_SEEN) == BNO_SCAN_RECORDS_SEEN);
	while (BnoProbe_GetScanState() == BNO_SCAN_RUNNING)
		cycle();
	mock_advance(5000);
	run_probe();
	settle_records();
	CHECK_EQ(mainInfo.scanGeneration, 2);
	global.I2C_SystemStatus = HAL_ERROR;
	mock_advance(5000);
	request();
	settle_records();
	CHECK_EQ(mainInfo.result, BNO_RESULT_NOT_ALLOWED);
	CHECK_EQ(mainInfo.scanGeneration, 3);
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_NONE);

	setup("the generation wraps around");
	bnoProbe.scanGeneration = 255;
	run_probe();
	settle_records();
	CHECK_EQ(mainInfo.scanGeneration, 0);
}

static void t_scan_guess(void)
{
	setup("scan: the device names of the table are guesses of the address table of the RTE, unknown addresses have none");
	CHECK_EQ(BnoScan_GuessName(DEVICE_ACCELARATOR_303AGR >> 1) != 0, 1);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_ACCELARATOR_303AGR >> 1), "acc") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_ACCELARATOR_MMA8452Q >> 1), "acc") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_COMPASS_303D >> 1), "mag") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_COMPASS_303AGR >> 1), "mag") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_COMPASS_HMC5883L >> 1), "mag") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_BATTERYGAUGE >> 1), "gau") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_EXTERNAL_ADC >> 1), "adc") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_PRESSURE_MS5837 >> 1), "prs") == 0);
	CHECK(strcmp(BnoScan_GuessName(DEVICE_PRESSURE_MS5803 >> 1), "prs") == 0);
	CHECK(strcmp(BnoScan_GuessName(BNO_PROBE_HALADDR_4A >> 1), "bno") == 0);
	CHECK(strcmp(BnoScan_GuessName(BNO_PROBE_HALADDR_4B >> 1), "bno") == 0);
	for (unsigned address = 0; address < 256; address++) {
		int inTable = address == 0x19 || address == 0x1C || address == 0x1E || address == 0x4A || address == 0x4B || address == 0x64 || address == 0x68 || address == 0x76 || address == 0x77;

		CHECK_EQ(BnoScan_GuessName(address) != 0, inTable);
	}
}

/* ---- the scan of the I2C bus ---- */

static void run_scan(void)
{
	unsigned n = 0;

	while (BnoProbe_GetScanState() == BNO_SCAN_RUNNING && n++ < 200)
		cycle();
}

static unsigned acked_addresses(const uint8_t bitmap[BNO_SCAN_BITMAP_SIZE], uint8_t out[BNO_SCAN_ADDR_CNT])
{
	unsigned n = 0;

	for (unsigned address = 0; address < 256; address++)
		if (BnoScan_GetBit(bitmap, address))
			out[n++] = (uint8_t)address;
	return n;
}

/* what the scan sent to the bus: only IsDeviceReady with the write bit (HAL address 2 * address), every address of 0x08 to 0x77 once and in order, one trial, no data, no read */
static void check_scan_traffic(unsigned expectedProbes, unsigned copies)
{
	unsigned n = 0;

	CHECK_EQ(mock.counts['X'], 0);
	CHECK_EQ(mock.counts['y'], 0);
	CHECK_EQ(mock.counts['Q'], expectedProbes);
	if (expectedProbes)
		CHECK_EQ(mock.scanTrialsMin, 1);			/* one trial: one start and one address per address */
	CHECK(mock.scanTrialsMax <= 1);
	CHECK(mock.scanTimeoutMax <= 5);
	for (unsigned i = 0; i < mock.numLog; i++) {
		const MockEvent *e = &mock.log[i];

		if (e->type != 'Q')
			continue;
		CHECK((e->addr & 1u) == 0);
		CHECK(e->addr >> 1 >= BNO_SCAN_FIRST_ADDR && e->addr >> 1 <= BNO_SCAN_LAST_ADDR);
		if (copies == 1 && expectedProbes == BNO_SCAN_ADDR_CNT)
			CHECK_EQ(e->addr >> 1, BNO_SCAN_FIRST_ADDR + n);
		n++;
	}
	CHECK_EQ(n, mock.counts['Q'] < MOCK_LOG_SIZE ? mock.counts['Q'] : MOCK_LOG_SIZE);
	check_traffic(0);
}

static void t_scan_all_nack(void)
{
	uint8_t list[BNO_SCAN_ADDR_CNT];
	unsigned steps;

	setup("scan: all addresses NACK");
	CHECK_EQ(run_probe(), 2);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_RUNNING);
	CHECK_EQ(mock.counts['Q'], 0);				/* the scan starts with the step after the probe */
	run_scan();
	steps = stepsDone;
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_DONE);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);		/* the result of the probe of the BNO08x is not changed by the scan */
	CHECK_EQ(scanSteps, BNO_SCAN_ADDR_CNT / BNO_SCAN_PER_STEP);
	CHECK_EQ(steps, 2 + BNO_SCAN_ADDR_CNT / BNO_SCAN_PER_STEP);
	CHECK_EQ(bnoProbe.scan.count, 0);
	CHECK_EQ(bnoProbe.scan.next, BNO_SCAN_ADDR_CNT);
	CHECK_EQ(mock.counts['D'], 0);				/* a NACK is not a fault */
	CHECK(!BnoProbe_IsLocked());
	check_scan_traffic(BNO_SCAN_ADDR_CNT, 1);
	settle_records();
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_DONE);
	CHECK_EQ(mainInfo.scanCount, 0);
	CHECK_EQ(mainInfo.scanProbed, BNO_SCAN_ADDR_CNT);
	CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), 0);
	CHECK_EQ(mainInfo.result, BNO_RESULT_NO_ACK);
	CHECK_EQ(maxScanStepMs, BNO_SCAN_PER_STEP);	/* 1 ms per address in the model */
	check_bus_ok();
	printf("  probe and scan: %u steps = %u ms at 9 steps per second, longest step of the scan %u ms of bus time in the model (0.3 ms per address on the real bus)\n", steps, steps * 1000 / 9, maxScanStepMs);

	/* the steps after the end of the scan do not touch the bus */
	for (unsigned i = 0; i < 30; i++)
		cycle();
	CHECK_EQ(mock.counts['Q'], BNO_SCAN_ADDR_CNT);
}

static void t_scan_known(void)
{
	uint8_t list[BNO_SCAN_ADDR_CNT];
	static const uint8_t known[] = {0x19, 0x1E, 0x64, 0x76};

	setup("scan: the known devices acknowledge, nothing else (the positive control)");
	for (unsigned i = 0; i < sizeof(known); i++)
		mock.scan[known[i]] = MOCK_ACK;
	run_probe();
	run_scan();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_DONE);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);		/* the BNO08x did not answer, the others did */
	CHECK_EQ(bnoProbe.scan.count, sizeof(known));
	settle_records();
	CHECK_EQ(mainInfo.scanCount, sizeof(known));
	CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), sizeof(known));
	for (unsigned i = 0; i < sizeof(known); i++) {
		CHECK_EQ(list[i], known[i]);
		CHECK(BnoScan_GuessName(list[i]) != 0);
	}
	check_scan_traffic(BNO_SCAN_ADDR_CNT, 1);
	check_bus_ok();

	setup("scan: the first and the last address, an unknown address, and the BNO08x addresses through the scan helper");
	mock.scan[0x08] = MOCK_ACK;
	mock.scan[0x77] = MOCK_ACK;
	mock.scan[0x5C] = MOCK_ACK;					/* not in the table of the RTE */
	mock.scan[0x4A] = MOCK_ACK;
	mock.ready[0] = MOCK_NACK;					/* the probe of the BNO08x says no at 0x4A, the scan says yes: two different calls, the scan is not decided by the probe */
	run_probe();
	run_scan();
	settle_records();
	CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), 4);
	CHECK_EQ(list[0], 0x08);
	CHECK_EQ(list[1], 0x4A);
	CHECK_EQ(list[2], 0x5C);
	CHECK_EQ(list[3], 0x77);
	CHECK(BnoScan_GuessName(0x5C) == 0);			/* shown as unknown */
	CHECK(BnoScan_GuessName(0x4A) != 0);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);
	check_scan_traffic(BNO_SCAN_ADDR_CNT, 1);
	check_bus_ok();

	setup("scan after a BNO08x which answers: the scan follows the probe and does not change its result");
	mock.ready[0] = MOCK_ACK;
	mock.scan[0x4A] = MOCK_ACK;
	queue_product_id(3, 2, 10004563u, 4242u, 1);
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	run_scan();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_DONE);
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_PRODUCT_ID);
	settle_records();
	CHECK_EQ(mainInfo.partNumber, 10004563u);
	CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), 1);
	CHECK_EQ(list[0], 0x4A);
	CHECK_EQ(mock.counts['r'], 1);					/* the one read of the probe, none by the scan */
	CHECK_EQ(mock.counts['W'], 1);
	check_scan_traffic(BNO_SCAN_ADDR_CNT, 1);
	check_bus_ok();
}

static void t_scan_faults(void)
{
	static const uint8_t addresses[] = {0x08, 0x09, 0x32, 0x33, 0x5C, 0x76, 0x77};
	static const MockOutcome outcomes[] = {MOCK_TIMEOUT_LOCKED, MOCK_TIMEOUT, MOCK_BUSY};
	static const char *const names[] = {"time out with the handle left locked", "time out", "HAL_BUSY"};
	char title[100];

	for (unsigned o = 0; o < 3; o++) {
		for (unsigned a = 0; a < sizeof(addresses); a++) {
			uint8_t address = addresses[a];
			unsigned acksBefore = (address > 0x19) + (address > 0x1E);
			unsigned calls;
			uint8_t list[BNO_SCAN_ADDR_CNT];

			snprintf(title, sizeof(title), "scan: %s at 0x%02X: one reset of the bus, lock, no more access", names[o], address);
			setup(title);
			mock.scan[0x19] = MOCK_ACK;
			mock.scan[0x1E] = MOCK_ACK;
			mock.scan[address] = outcomes[o];
			run_probe();
			run_scan();
			CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_BUS_FAULT);
			CHECK_EQ(bnoProbe.scan.faultAddress, address);
			CHECK_EQ(bnoProbe.scan.next, address - BNO_SCAN_FIRST_ADDR);		/* the faulty address was the last one probed */
			CHECK_EQ(bnoProbe.scan.count, acksBefore);
			CHECK(BnoProbe_IsLocked());
			CHECK_EQ(mock.counts['D'], 2);			/* TestAndClear and the deinit of the one reset */
			CHECK_EQ(mock.counts['I'], 1);
			CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_NO_ACK);
			CHECK_EQ(mock.counts['Q'], address - BNO_SCAN_FIRST_ADDR + 1);
			calls = mock.counts['Q'] + busCalls();
			for (unsigned i = 0; i < 40; i++) {		/* the page is shown for a long time, and again after a pause */
				mock_advance(1000);
				request();
				cycle();
			}
			CHECK_EQ(mock.counts['Q'] + busCalls(), calls);
			CHECK_EQ(mock.counts['D'], 2);
			CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_BUS_FAULT);
			settle_records();
			CHECK_EQ(mainInfo.scanState, BNO_SCAN_BUS_FAULT);
			CHECK_EQ(mainInfo.scanFaultAddress, address);
			CHECK_EQ(mainInfo.scanCount, acksBefore);
			CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), acksBefore);	/* what was found before the fault is kept */
			check_scan_traffic(mock.counts['Q'], 1);
			check_bus_ok();
		}
	}

	setup("scan: the reset of the bus fails: the status is as MX_I2C1_Init() sets it, the scheduler repairs it, the lock stays");
	mock.scan[0x40] = MOCK_TIMEOUT_LOCKED;
	mock.initResult = HAL_ERROR;
	run_probe();
	run_scan();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_BUS_FAULT);
	CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);
	CHECK_EQ(mock.counts['I'], 1);
	CHECK_EQ(i2c_errors, 0);
	mock.initResult = HAL_OK;
	MX_I2C1_TestAndClear();
	I2C_DeInit();
	MX_I2C1_Init();
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	{
		unsigned q = mock.counts['Q'];

		for (unsigned i = 0; i < 20; i++) {
			mock_advance(5000);
			request();
			cycle();
		}
		CHECK_EQ(mock.counts['Q'], q);
		CHECK(!BnoProbe_IsRunning());
	}
	check_bus_ok();

	setup("scan: SDA stuck low: the reset is bounded and writes only the clock of the bus");
	mock.scan[0x40] = MOCK_TIMEOUT_LOCKED;
	mock.sda = GPIO_PIN_RESET;
	run_probe();
	run_scan();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_BUS_FAULT);
	CHECK(mock.counts['G'] > 0);
	CHECK(mock.counts['G'] <= 2 * 20 * 4);
	CHECK(mock.counts['T'] <= 2 * 20 * 4);
	CHECK_EQ(mock.gpioWritesOtherThanScl, 0);
	mock.sda = GPIO_PIN_SET;

	setup("no scan after a bus fault of the probe of the BNO08x");
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	run_probe();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_BUS_FAULT);
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
	for (unsigned i = 0; i < 30; i++) {
		request();
		cycle();
	}
	CHECK_EQ(mock.counts['Q'], 0);
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
	settle_records();
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_NONE);
	check_bus_ok();
}

static void t_scan_aborts(void)
{
	static const int modes[] = {MODE_CALIB, MODE_DIVE, MODE_SLEEP};
	static const char *const names[] = {"the compass calibration", "the dive mode", "the sleep mode"};
	char title[100];
	uint8_t list[BNO_SCAN_ADDR_CNT];

	for (unsigned m = 0; m < 3; m++) {
		unsigned q;

		snprintf(title, sizeof(title), "scan: aborted by %s, without access of the bus", names[m]);
		setup(title);
		mock.scan[0x19] = MOCK_ACK;
		mock.scan[0x64] = MOCK_ACK;
		run_probe();
		for (unsigned i = 0; i < 14; i++)			/* 28 addresses: 0x08 to 0x23 */
			cycle();
		CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_RUNNING);
		CHECK_EQ(bnoProbe.scan.count, 1);
		q = mock.counts['Q'];
		global.mode = modes[m];
		cycle();
		CHECK_EQ(mock.counts['Q'], q);
		CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_ABORTED);
		for (unsigned i = 0; i < 20; i++)
			cycle();
		CHECK_EQ(mock.counts['Q'], q);
		settle_records();
		CHECK_EQ(mainInfo.scanState, BNO_SCAN_ABORTED);
		CHECK_EQ(mainInfo.scanProbed, 28);
		CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), 1);	/* what was found until then is kept */
		CHECK_EQ(list[0], 0x19);
		check_scan_traffic(q, 1);
		check_bus_ok();
	}

	setup("scan: stopped when the surface mode is entered again (BnoProbe_Abort()), and the request which goes on does not start another");
	run_probe();
	for (unsigned i = 0; i < 5; i++)
		cycle();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_RUNNING);
	global.mode = MODE_SLEEP;
	global.mode = MODE_SURFACE;
	BnoProbe_Abort();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_ABORTED);
	{
		unsigned q = mock.counts['Q'];

		for (unsigned i = 0; i < 30; i++) {
			request();
			cycle();
		}
		CHECK_EQ(mock.counts['Q'], q);
	}
	check_bus_ok();

	setup("scan: not run, and stopped, while global.I2C_SystemStatus is not HAL_OK, which it does not change");
	run_probe();
	for (unsigned i = 0; i < 5; i++)
		cycle();
	{
		unsigned q = mock.counts['Q'];

		global.I2C_SystemStatus = HAL_ERROR;		/* a failed access of the pressure sensor, the scheduler repairs it */
		for (unsigned i = 0; i < 5; i++)
			cycle();
		CHECK_EQ(mock.counts['Q'], q);
		CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_ABORTED);
		CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);
		CHECK_EQ(i2c_errors, 0);
	}

	setup("scan: stopped after BNO_SCAN_MAX_MS if the steps do not come, not before");
	run_probe();
	for (unsigned i = 0; i < 5; i++)
		cycle();
	mock.tick = bnoProbe.scan.startTick + BNO_SCAN_MAX_MS - 100;		/* cycle() adds 100 ms */
	cycle();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_RUNNING);
	mock.tick = bnoProbe.scan.startTick + BNO_SCAN_MAX_MS - 99;
	{
		unsigned q = mock.counts['Q'];

		cycle();
		CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_ABORTED);
		CHECK_EQ(mock.counts['Q'], q);
	}

	setup("no scan after a probe of the BNO08x which was aborted");
	mock.ready[0] = MOCK_ACK;
	request();
	cycle();
	global.mode = MODE_DIVE;
	cycle();
	CHECK_EQ(BnoProbe_GetResult(), BNO_RESULT_ABORTED);
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
	global.mode = MODE_SURFACE;
	for (unsigned i = 0; i < 10; i++)
		cycle();
	CHECK_EQ(mock.counts['Q'], 0);
	check_bus_ok();

	setup("no scan when the probe is not allowed: not an OSTC 5, or a bus which is not OK");
	gpioVersion = 0;
	request();
	for (unsigned i = 0; i < 20; i++)
		cycle();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
	gpioVersion = 1;
	global.I2C_SystemStatus = HAL_ERROR;
	mock_advance(5000);
	request();
	for (unsigned i = 0; i < 20; i++)
		cycle();
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
	CHECK_EQ(mock.counts['Q'], 0);
	CHECK_EQ(busCalls(), 0);
	CHECK_EQ(global.I2C_SystemStatus, HAL_ERROR);
	CHECK_EQ(i2c_errors, 0);

	setup("no scan in the dive mode, the compass calibration and the sleep mode, whatever the request");
	for (int mode = 0; mode <= MODE_POWERUP; mode++) {
		if (mode == MODE_SURFACE)
			continue;
		global.mode = mode;
		mock_advance(10000);
		request();
		for (unsigned i = 0; i < 5; i++)
			cycle();
	}
	CHECK_EQ(mock.counts['Q'], 0);
	CHECK_EQ(busCalls(), 0);
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);
}

static void t_scan_trigger(void)
{
	setup("scan: once per trigger, the request goes on for 30 s while the page is shown");
	run_probe();
	for (unsigned i = 0; i < 300; i++) {
		request();
		cycle();
	}
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_DONE);
	CHECK_EQ(mock.counts['Q'], BNO_SCAN_ADDR_CNT);
	CHECK_EQ(mock.counts['R'], 2);
	check_scan_traffic(BNO_SCAN_ADDR_CNT, 1);

	setup("scan: the page is left for 3 s: a new probe and a new scan, which replaces the result of the first");
	mock.scan[0x19] = MOCK_ACK;
	run_probe();
	run_scan();
	settle_records();
	CHECK_EQ(mainInfo.scanCount, 1);
	CHECK_EQ(mainInfo.scanGeneration, 1);
	mock.scan[0x19] = MOCK_NACK;
	mock.scan[0x1E] = MOCK_ACK;
	mock.tick = bnoProbe.lastRequestTick + 2999;		/* not yet */
	request();
	CHECK(!BnoProbe_IsRunning());
	mock.tick = bnoProbe.lastRequestTick + 3000;
	request();
	CHECK(BnoProbe_IsRunning());
	CHECK_EQ(BnoProbe_GetScanState(), BNO_SCAN_NONE);	/* removed at once, the new one starts after the probe of the BNO08x */
	for (unsigned i = 0; i < 14; i++)
		cycle();
	CHECK_EQ(mainInfo.scanGeneration, 2);
	CHECK_EQ(mainInfo.scanCount, 0);					/* the bitmap of the first probe is not shown with the second */
	CHECK_EQ(mainInfo.scanBitmap[1], 0);
	run_scan();
	settle_records();
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_DONE);
	CHECK_EQ(mainInfo.scanCount, 1);
	CHECK_EQ(BnoScan_GetBit(mainInfo.scanBitmap, 0x1E), 1);
	CHECK_EQ(BnoScan_GetBit(mainInfo.scanBitmap, 0x19), 0);
	CHECK_EQ(mock.counts['Q'], 2 * BNO_SCAN_ADDR_CNT);
	check_scan_traffic(2 * BNO_SCAN_ADDR_CNT, 2);
	check_bus_ok();
}

static void t_scan_transport(void)
{
	uint8_t list[BNO_SCAN_ADDR_CNT];
	uint8_t truth[BNO_SCAN_BITMAP_SIZE];
	static const uint8_t acks[] = {0x08, 0x19, 0x1E, 0x4B, 0x5C, 0x64, 0x76, 0x77};

	setup("scan transport: records with one wrong bit (one in three) are ignored, the bitmap shown is never more than was found, and all of it arrives");
	memset(truth, 0, sizeof(truth));
	for (unsigned i = 0; i < sizeof(acks); i++) {
		mock.scan[acks[i]] = MOCK_ACK;
		BnoScan_SetBit(truth, acks[i]);
	}
	corruptRecords = 3;
	run_probe();
	while (BnoProbe_GetScanState() == BNO_SCAN_RUNNING) {
		cycle();
		for (unsigned address = 0; address < 256; address++)
			if (BnoScan_GetBit(mainInfo.scanBitmap, address))
				CHECK(BnoScan_GetBit(truth, address));		/* never an address which did not answer */
		CHECK(mainInfo.scanCount <= sizeof(acks));
		CHECK(mainInfo.scanProbed <= BNO_SCAN_ADDR_CNT);
	}
	for (unsigned i = 0; i < 6 * BNO_REC_CNT; i++)		/* with one record in three lost, six turns are enough here */
		cycle();
	CHECK(corruptedRecords > 20);
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_DONE);
	CHECK_EQ(mainInfo.scanCount, sizeof(acks));
	CHECK_EQ(acked_addresses(mainInfo.scanBitmap, list), sizeof(acks));
	CHECK(memcmp(mainInfo.scanBitmap, truth, sizeof(truth)) == 0);
	printf("  %u records of the turns were corrupted and ignored\n", corruptedRecords);

	setup("scan transport: without corruption the whole result is on the main CPU one turn of the records (13 steps, 1.4 s) after the end of the scan");
	for (unsigned i = 0; i < sizeof(acks); i++)
		mock.scan[acks[i]] = MOCK_ACK;
	run_probe();
	run_scan();
	for (unsigned i = 0; i < BNO_REC_CNT; i++)
		cycle();
	CHECK(memcmp(mainInfo.scanBitmap, truth, sizeof(truth)) == 0);
	CHECK_EQ(mainInfo.scanState, BNO_SCAN_DONE);
	CHECK_EQ(mainInfo.recordsSeen, (1u << BNO_REC_CNT) - 1u);
}

/* the scan has to come after the pressure sensor, the compass and the ambient light in the cycle of the surface mode, and the scheduler must not give it more than one step per cycle */
static void t_scan_schedule(void)
{
	static char text[400000];
	FILE *f = fopen("../../Small_CPU/Src/scheduler.c", "rb");
	size_t n;
	const char *function;
	const char *pressure, *compass, *light, *probe, *tail;

	setup("scheduler: the step of the scan is after the pressure sensor, the compass and the ambient light of the same cycle");
	CHECK(f != NULL);
	if (!f)
		return;
	n = fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	text[n] = 0;
	function = strstr(text, "void scheduleSurfaceMode(void)");
	CHECK(function != NULL);
	if (!function)
		return;
	pressure = strstr(function, "pressure_update_alternating();");
	compass = strstr(function, "compass_read();");
	light = strstr(function, "adc_ambient_light_sensor_get_data();");
	probe = strstr(function, "BnoProbe_Step();");
	tail = strstr(function, "Evaluate tissues");
	CHECK(pressure && compass && light && probe && tail);
	if (!(pressure && compass && light && probe && tail))
		return;
	CHECK(pressure < compass && compass < light && light < probe && probe < tail);
	CHECK(strstr(function, "counterPressure100msec * 100 + 20") != NULL);
	CHECK(strstr(function, "counterCompass100msec * 100 + 50") != NULL);
	CHECK(strstr(function, "counterAmbientLight100msec * 100 + 70") != NULL);
	CHECK(strstr(probe - 120, "counterProbe100msec < 9 && ticksdiff >= Scheduler.counterProbe100msec * 100 + 75") != NULL);
	CHECK(strstr(probe, "counterProbe100msec++;") != NULL && strstr(probe, "counterProbe100msec++;") < tail);		/* one step per cycle, at most 9 per second */
}

static void t_step_time(void)
{
	setup("the longest step of a probe with the product ID");
	mock.ready[1] = MOCK_ACK;
	queue_advertisement();
	queue_reset_complete();
	queue_init_response();
	queue_product_id(3, 2, 1u, 2u, 0);
	CHECK_EQ(run_probe(), 2 + 1 + 4);
	printf("  longest step %u ms of bus time, at most %u bus calls per step, %u steps = %u ms\n", maxStepMs, maxBusCallsPerStep, stepsDone, stepsDone * 100);
	CHECK(maxStepMs <= 14);
	CHECK(maxBusCallsPerStep <= 1);

	setup("the longest probe without product ID: 13 steps, 9 of them per second");
	mock.ready[1] = MOCK_ACK;
	run_probe();
	printf("  %u steps = %u ms\n", stepsDone, stepsDone * 100);
	CHECK(stepsDone <= 13);
	CHECK(maxStepMs <= 14);
}

static void t_helpers_alone(void)
{
	uint8_t data[6] = {1, 2, 3, 4, 5, 6};

	setup("the helpers of i2c.c do not touch the status and the error counter, whatever the HAL says");
	global.I2C_SystemStatus = HAL_OK;
	mock.ready[0] = MOCK_ACK;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_OK);
	CHECK_EQ(I2C_Probe_Transmit(0x94, data, 6), I2C_PROBE_OK);
	CHECK_EQ(I2C_Probe_Receive(0x94, data, 6), I2C_PROBE_OK);
	mock.ready[0] = MOCK_NACK;
	mock.write = MOCK_NACK;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_NACK);
	CHECK_EQ(I2C_Probe_Transmit(0x94, data, 6), I2C_PROBE_NACK);
	mock.read[mock.numRead] = MOCK_NACK;
	CHECK_EQ(I2C_Probe_Receive(0x94, data, 6), I2C_PROBE_NACK);
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);
	mock.write = MOCK_TIMEOUT;
	CHECK_EQ(I2C_Probe_Transmit(0x94, data, 6), I2C_PROBE_FAULT);
	mock.ready[0] = MOCK_BUSY;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_FAULT);
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_FAULT);
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);

	setup("IsDeviceReady with the number of trials of the caller: 2 for the BNO08x, any other for an address scan");
	mock.ready[0] = MOCK_NACK;
	CHECK_EQ(I2C_Probe_IsDeviceReady(0x94), I2C_PROBE_NACK);
	CHECK_EQ(mock.lastTrials, 2);
	CHECK_EQ(mock.lastTimeout, 5);
	CHECK_EQ(I2C_Probe_IsDeviceReadyTrials(0x94, 1), I2C_PROBE_NACK);
	CHECK_EQ(mock.lastTrials, 1);
	CHECK_EQ(mock.lastTimeout, 5);
	mock.ready[0] = MOCK_ACK;
	CHECK_EQ(I2C_Probe_IsDeviceReadyTrials(0x94, 1), I2C_PROBE_OK);
	mock.ready[0] = MOCK_TIMEOUT_LOCKED;
	CHECK_EQ(I2C_Probe_IsDeviceReadyTrials(0x94, 1), I2C_PROBE_FAULT);
	CHECK_EQ(I2C_Probe_IsDeviceReadyTrials(0x94, 1), I2C_PROBE_FAULT);			/* the handle is still locked: HAL_BUSY */
	CHECK_EQ(global.I2C_SystemStatus, HAL_OK);
	CHECK_EQ(i2c_errors, 0);

	/* a NACK which leaves the handle in the wrong state is a fault */
	I2cHandle.State = HAL_I2C_STATE_BUSY_TX;
	CHECK_EQ(I2C_Probe_Classify(HAL_ERROR), I2C_PROBE_FAULT);
	I2cHandle.State = HAL_I2C_STATE_READY;
	I2cHandle.Lock = HAL_LOCKED;
	CHECK_EQ(I2C_Probe_Classify(HAL_ERROR), I2C_PROBE_FAULT);
	I2cHandle.Lock = HAL_UNLOCKED;
}

int main(void)
{
	t_no_ack();
	t_ack4a_no_shtp();
	t_ack4b_no_shtp();
	t_write_nack();
	t_advertisement();
	t_product_id();
	t_product_id_first();
	t_fragmented();
	t_error_list();
	t_continuation();
	t_garbage();
	t_slow_reads();
	t_faults();
	t_no_probe_after_fault();
	t_recovery_fails();
	t_recovery_sda_stuck();
	t_aborts();
	t_requests_outside_surface();
	t_trigger_rules();
	t_not_allowed();
	t_two_probes();
	t_records();
	t_scan_records();
	t_scan_generation();
	t_scan_guess();
	t_scan_all_nack();
	t_scan_known();
	t_scan_faults();
	t_scan_aborts();
	t_scan_trigger();
	t_scan_transport();
	t_scan_schedule();
	t_step_time();
	t_helpers_alone();

	printf("\n%u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
