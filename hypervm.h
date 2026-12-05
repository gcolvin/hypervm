// hypervm.c entry point, exposed so it could be driven from another main()
extern void hyper_vm(const char* address, int port, int max_live, const char* executable, char** args);
