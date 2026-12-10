#ifndef AUX_H
#define AUX_H

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
#include <vector>
#include "fpath.h"
#include <fstream>
#include <sys/stat.h>
#include "q.h"
#include <array>
#include <pthread.h>

using namespace std;

int connect_to_server(int port, string ip, int* client_fd);
int create_connection(int port, int* server_fd, struct sockaddr_in*);
int create_listen(int port, int* server_fd, struct sockaddr_in*);
int read_args_client(int argc,char** argv,int* port, string* ip, string* dir);
int read_args(int argc,char** argv,int* port, int* thread_pool_size, int* q_size, int* block_size);
int get_files_info(char* path, fpath** , int);
void send_path(int,char* path);
char* get_path(int);
void get_info(int,int*);
void send_info(int, int);
int get_file(int, int);
void send_files(int,fpath*, int);
void send_file(int,fpath*, int);

int send_data(int sock, char* buf, int size);
char* read_data(int sock, int size);
void printDirs(fpath*);
void createDirs(string);

void push_entries(int socket ,q** file_q_ptr, fpath* file, pthread_mutex_t& lock, pthread_mutex_t& full, pthread_mutex_t& empty, pthread_mutex_t&, pthread_cond_t&, pthread_cond_t&, pthread_t);
void push_entry(int socket ,q** file_q_ptr, fpath* file, pthread_mutex_t& lock, pthread_mutex_t& full, pthread_mutex_t& empty, pthread_mutex_t&, pthread_cond_t&, pthread_cond_t&, pthread_t);
void work(q_node*, int);
bool is_busy(q_node*, int* , int);
void printq(q*);
void respond(int);
int wait_respond(int);
void num_of_files(int*, fpath*);
void set_max_in_comm_vector(int, int, vector<std::array<int, 3>>*);
void set_server_root(string root);
string resolve_request(string req);
string client_path(string path);
void free_tree(fpath*);

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#endif
