#pragma once

// Foreground diagnostics; mapping probes do not execute the application.
void application_mapping_test(void);
void application_admission_test(unsigned int id);
void application_execution_test(void);
void application_termination_test(void);
void application_runtime_test(void);
void application_startup_test(void);
