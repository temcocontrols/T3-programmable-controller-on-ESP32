/* Validation fault for the lint check. cppcheck should report division by zero. */
int copilot_validation_lint(int value)
{
	int divisor = 0;
	return value / divisor;
}
