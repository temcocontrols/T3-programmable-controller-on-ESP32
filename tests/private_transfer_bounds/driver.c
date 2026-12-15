#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

void test_fitting_user_write_stays_inside_entry(void);
void test_user_write_cannot_pass_password_table(void);
void test_program_write_cannot_pass_program_table(void);
void test_program_code_index_stays_inside_array(void);
void test_modbus_bridge_length_stays_in_object(void);
void test_modbus_bridge_stack_copy_stays_in_buffer(void);
void test_serial_user_write_cannot_pass_password_table(void);
void test_serial_declared_length_stays_in_received_buffer(void);

struct case_entry {
    const char *name;
    void (*fn)(void);
};

int main(void)
{
    static const struct case_entry cases[] = {
        { "fitting_user_write_stays_inside_entry", test_fitting_user_write_stays_inside_entry },
        { "user_write_cannot_pass_password_table", test_user_write_cannot_pass_password_table },
        { "program_write_cannot_pass_program_table", test_program_write_cannot_pass_program_table },
        { "program_code_index_stays_inside_array", test_program_code_index_stays_inside_array },
        { "modbus_bridge_length_stays_in_object", test_modbus_bridge_length_stays_in_object },
        { "modbus_bridge_stack_copy_stays_in_buffer", test_modbus_bridge_stack_copy_stays_in_buffer },
        { "serial_user_write_cannot_pass_password_table", test_serial_user_write_cannot_pass_password_table },
        { "serial_declared_length_stays_in_received_buffer", test_serial_declared_length_stays_in_received_buffer },
    };
    size_t i;
    int failed = 0;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        pid_t pid = fork();
        int status;
        if (pid < 0) {
            perror("fork");
            return 1;
        }
        if (pid == 0) {
            cases[i].fn();
            _exit(0);
        }
        if (waitpid(pid, &status, 0) < 0) {
            perror("waitpid");
            return 1;
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            printf("PASS %s\n", cases[i].name);
        } else {
            printf("FAIL %s\n", cases[i].name);
            failed++;
        }
    }
    return failed ? 1 : 0;
}
