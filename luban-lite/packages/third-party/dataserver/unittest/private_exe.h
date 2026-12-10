
#ifndef TEST_PRIVATE_EXE_H_
#define TEST_PRIVATE_EXE_H_

#include "d211adasweb_check.h"

Suite *make_private_exe_suite(void);

/* This is a redefine for "main" in main.c */
int exe_main(int argc, char *argv[]);

#endif /* TEST_PRIVATE_H_ */
