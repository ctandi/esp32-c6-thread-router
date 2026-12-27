// SPDX-License-Identifier: MPL-2.0
// sources: components/updater/update_logic.c
#include "update_logic.h"
#include "test.h"

int main(void)
{
    CHECK(version_compare("0.1.0", "0.1.1") < 0);
    CHECK(version_compare("0.10.0", "0.9.9") > 0);
    CHECK(version_compare("1.0.0", "1.0.0") == 0);
    CHECK(version_compare("1.0.0-beta.1", "1.0.0") < 0);
    CHECK(version_compare("1.0.0-beta.2", "1.0.0-beta.10") < 0);
    CHECK(version_compare("1.0.1-beta.1", "1.0.0") > 0);
    CHECK(version_is_valid("0.1.0-beta.1"));
    CHECK(!version_is_valid("1.0"));
    CHECK(!version_is_valid("1.0.0-beta"));
    CHECK(!version_is_valid("1.0.0x"));
    CHECK(!version_is_valid("latest"));

    selftest_input_t in = {.elapsed_s = 20, .web_ok = true, .wifi_connected = true};
    CHECK(selftest_step(&in) == SELFTEST_ACCEPT);
    in.has_network = true;
    CHECK(selftest_step(&in) == SELFTEST_WAIT);
    in.thread_ok = true;
    CHECK(selftest_step(&in) == SELFTEST_ACCEPT);
    in.thread_ok = false;
    in.elapsed_s = SELFTEST_LIMIT_S;
    CHECK(selftest_step(&in) == SELFTEST_ROLLBACK);
    // Firmware that cannot connect to Wi-Fi must not be kept.
    in.thread_ok = true;
    in.wifi_connected = false;
    CHECK(selftest_step(&in) == SELFTEST_ROLLBACK);
    in.elapsed_s = SELFTEST_LIMIT_S - 1;
    CHECK(selftest_step(&in) == SELFTEST_WAIT);
    return TEST_DONE();
}
