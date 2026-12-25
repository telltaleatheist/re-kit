// window_libraries (test_window.cpp): two libraries and a program, by what it is built with.
#if defined(NEEDED_b)
int needed_b(void) { return 7; }
#elif defined(NEEDED_a)
int needed_b(void);
int needed_a(void) { return needed_b(); }
#else
int needed_a(void);
int main(void) { return needed_a(); }
#endif
