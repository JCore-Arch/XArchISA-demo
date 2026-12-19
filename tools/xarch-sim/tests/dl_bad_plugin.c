int missing_function(int x);

int plugin_bad(void) { return missing_function(1); }
