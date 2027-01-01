#include <unity.h>
#include "../../sdk/src/PeriodicJob.cpp"

namespace {
    uint32_t now = 0;
    int runs = 0;

    void at(const uint32_t ms) {
        now = ms;
        PeriodicJob::runDue(ms);
    }
}
uint32_t Clock::millis() { return now; }

void setUp() {
    now = 0;
    runs = 0;
}
void tearDown() {}

void test_runs_at_once_and_then_after_every_interval() {
    PeriodicJob job([] { ++runs; });
    job.setInterval(1000);
    at(5000);
    TEST_ASSERT_EQUAL(0, runs);  // not enabled
    job.setEnabled(true);
    at(5001);
    TEST_ASSERT_EQUAL(1, runs);
    // The answer takes a while, and the interval counts from when it's in
    at(9000);
    TEST_ASSERT_EQUAL(1, runs);
    job.done();
    at(9999);
    TEST_ASSERT_EQUAL(1, runs);
    at(10000);
    TEST_ASSERT_EQUAL(2, runs);
}

void test_answer_that_comes_after_the_frame_started() {
    PeriodicJob job([] { ++runs; });
    job.setInterval(1000);
    job.setEnabled(true);
    at(5000);
    now = 6001;
    job.done();
    PeriodicJob::runDue(6000);
    TEST_ASSERT_EQUAL(1, runs);
    at(7000);
    TEST_ASSERT_EQUAL(1, runs);
    at(7001);
    TEST_ASSERT_EQUAL(2, runs);
}

void test_request_during_a_run_leads_to_another() {
    PeriodicJob job([] { ++runs; });
    job.setEnabled(true);
    at(0);
    job.runNow();
    at(10);
    TEST_ASSERT_EQUAL(1, runs);
    job.done();
    at(20);
    TEST_ASSERT_EQUAL(2, runs);
    job.done();
    at(30);
    TEST_ASSERT_EQUAL(2, runs);
}

void test_pauses_while_disabled() {
    PeriodicJob job([] { ++runs; });
    job.setInterval(100);
    job.setEnabled(true);
    at(0);
    job.setEnabled(false);
    job.done();
    job.runNow();
    at(5000);
    TEST_ASSERT_EQUAL(1, runs);
    job.setEnabled(true);
    at(5001);
    TEST_ASSERT_EQUAL(2, runs);
}

void test_job_that_is_done_right_away() {
    PeriodicJob* self = nullptr;
    PeriodicJob job([&self] {
        ++runs;
        self->done();
    });
    self = &job;
    job.setInterval(50);
    job.setEnabled(true);
    at(0);
    at(49);
    TEST_ASSERT_EQUAL(1, runs);
    at(50);
    TEST_ASSERT_EQUAL(2, runs);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_runs_at_once_and_then_after_every_interval);
    RUN_TEST(test_answer_that_comes_after_the_frame_started);
    RUN_TEST(test_request_during_a_run_leads_to_another);
    RUN_TEST(test_pauses_while_disabled);
    RUN_TEST(test_job_that_is_done_right_away);
    return UNITY_END();
}
