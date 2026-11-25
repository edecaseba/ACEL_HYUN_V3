#include <unity.h>

extern void run_pid_tests(void);
extern void run_overcurrent_tests(void);
extern void run_main_tests(void);
extern void run_endpoint_limits_tests(void);
extern void run_predictive_braking_tests(void);
extern void run_limit_adjust_tests(void);

int main(void) {
    UNITY_BEGIN();

    run_pid_tests();
    run_overcurrent_tests();
    run_main_tests();
    run_endpoint_limits_tests();
    run_predictive_braking_tests();
    run_limit_adjust_tests();

    return UNITY_END();
}
