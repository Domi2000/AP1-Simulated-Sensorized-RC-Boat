#ifndef chlorpyrifos_sensor_h
#define baseline_conductance 0.29 // How easily the MIP film conducts before any chlorpyrfios binds
#define max_drop 0.30 // The largest signal when every cavity is filled with chlorpyrifos
#define affinity 0.1 // How strongly cavities grab chlorpyrifos

float calc_signal(float c);
void fit_log_line(const float *C, const float *S, int n, float *m, float *b);
float ppb_log_fit(float I0, float I, float m, float b);
void test_unknowns(float *I, int size, float m, float b, float *tested_value);
bool init_chlorpyrifos_sensor();
void chlorpyrifos_command();
void console_print(float *I, float *ppb_calc, int size);
float chlorpyrifos_reading();
bool init_calibration_curve();
#endif