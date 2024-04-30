extern void hyper_vm(const char* program, const char* address, int port, int max);
extern void vm_exec();
extern int hypvm_python(const char* program);
extern int hypvm_rust(const char* program);
extern int vm_post(const char* address, int port);
