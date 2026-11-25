/* T00: parse a real (redacted) Shelly Plug S Gen3 response captured from the owner's device. */
#include <math.h>
#include <string.h>
#include "unity.h"
#include "sh.h"
#include "fixtures/real_gen3_get_json.h"

void setUp(void) {}
void tearDown(void) {}

static void test_real_gen3_plug(void)
{
    const char *ids[] = {"a0b1c2d3e4f5", "000000000000"};
    const uint8_t ch[] = {0, 0};
    sh_status_t o[2];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(REAL_GEN3_GET_JSON, strlen(REAL_GEN3_GET_JSON), ids, ch, 2, o));
    TEST_ASSERT_TRUE(o[0].found);
    TEST_ASSERT_TRUE(o[0].online);
    TEST_ASSERT_TRUE(o[0].on);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, o[0].power_w);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 238.9f, o[0].voltage_v);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, o[0].current_a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 269.511f, o[0].energy_wh);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 45.5f, o[0].temp_c);
    TEST_ASSERT_EQUAL_STRING("S3PL-20112EU", o[0].model);
    TEST_ASSERT_EQUAL_STRING("", o[0].name); /* settings.sys.device.name is null */
    TEST_ASSERT_FALSE(o[1].found);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_real_gen3_plug);
    return UNITY_END();
}
