#include "../header/aux.h"
#include "../header/fpath.h"
#include <signal.h>

using namespace std;

int block_size, new_socket, thread_pool_size;
q* file_q;
pthread_mutex_t q_lock, q_full, q_has_something, q_empty, vec_lock, print;
int* busy;
pthread_cond_t emp, f;

vector<std::array<int, 3>> comm_thread_info;

void* thread_func_worker(void* arg){
  int index = *((int*) arg);
  pthread_t id = pthread_self();

  while(1){
    pthread_mutex_lock(&q_empty);
    pthread_mutex_lock(&q_lock);

    while(file_q->empty()){
      pthread_mutex_unlock(&q_lock);
      pthread_cond_wait(&emp, &q_empty);
      pthread_mutex_lock(&q_lock);
      if(!file_q->empty()){
        break;
      }
    }

    pthread_mutex_unlock(&q_empty);

    q_node* entry;
    bool busyFlag;
    do{
      entry = file_q->front();
      if(entry == NULL){
        break;
      }else{
        file_q->pop();
        busyFlag = is_busy(entry,busy, thread_pool_size);
        if(busyFlag){
          file_q->push(entry);
        }
      }
    }while(busyFlag);

    if (entry == NULL){
      pthread_mutex_unlock(&q_lock);
      continue;
    }

    pthread_mutex_lock(&print);
    cout << "[Thread: " << id << "]: Received task <" << entry->get_file()->get_path() << ", " << entry->get_sock() << ">" << endl;
    pthread_mutex_unlock(&print);

    int temp_sock = entry->get_sock();

    busy[index] = temp_sock;

    if(file_q->size() <= file_q->capacity() - 1)
      pthread_cond_broadcast(&f);

    pthread_mutex_unlock(&q_lock);

    pthread_mutex_lock(&print);
    cout << "[Thread: " << id << "]: About to read file " << entry->get_file()->get_path() << endl;
    pthread_mutex_unlock(&print);

    work(entry, block_size);
    delete entry->get_file();
    delete entry;

    pthread_mutex_lock(&vec_lock);
    int i;
    for(i = 0; i < (int)comm_thread_info.size(); i++){
      if(comm_thread_info[i][0] == temp_sock){
          comm_thread_info[i][2] = comm_thread_info[i][2] + 1;
          break;
      }
    }

    if(comm_thread_info[i][1] == comm_thread_info[i][2]){
      close(temp_sock);

      comm_thread_info.erase(comm_thread_info.begin() + i);
    }
    pthread_mutex_unlock(&vec_lock);
    busy[index] = -1;
  }
  return NULL;
}

void* thread_func_comm(void* arg){
  pthread_t id = pthread_self();
  int current_socket = *((int*) arg);
  send_info(current_socket, block_size);

  char* path = get_path(current_socket);
  if(path == NULL){
    close(current_socket);
    delete((int*)arg);
    return NULL;
  }
  string strPath = resolve_request(string(path));
  delete[] path;
  if(strPath.empty()){
    pthread_mutex_lock(&print);
    cout << "[Thread: " << id << "]: Rejected request outside the server root" << endl;
    pthread_mutex_unlock(&print);
    close(current_socket);
    delete((int*)arg);
    return NULL;
  }

  pthread_mutex_lock(&print);
  cout << "[Thread: " << id << "]: About to scan directory " << strPath << endl;
  pthread_mutex_unlock(&print);

  fpath* root = new fpath(strPath, strPath,0, NULL, true);
  get_files_info((char*)strPath.c_str(), &root, root->get_depth());

  int counter = 0;
  num_of_files(&counter, root);

  if(counter == 0){
    close(current_socket);
    free_tree(root);
    delete((int*)arg);
    return NULL;
  }

  pthread_mutex_lock(&vec_lock);
  comm_thread_info.push_back({current_socket, counter, 0});
  pthread_mutex_unlock(&vec_lock);

  push_entries(current_socket, &file_q, root, q_lock, q_full, q_empty, print, emp, f, id);
  free_tree(root);
  delete((int*)arg);

  return NULL;
}

int main(int argc, char** argv)
{

  if (pthread_mutex_init(&q_lock, NULL) != 0) {
        printf("\n mutex init LOCK has failed\n");
        return 1;
  }

  if (pthread_mutex_init(&q_full, NULL) != 0) {
        printf("\n mutex init FULL has failed\n");
        return 1;
  }

  if (pthread_mutex_init(&q_empty, NULL) != 0) {
        printf("\n mutex init EMPTY has failed\n");
        return 1;
  }

  if (pthread_mutex_init(&vec_lock, NULL) != 0) {
        printf("\n mutex init VEC LOCK has failed\n");
        return 1;
  }

  if (pthread_mutex_init(&print, NULL) != 0) {
        printf("\n mutex init PRINT has failed\n");
        return 1;
  }

  int port, q_size;
  string root_dir = ".";
  if(argc == 11 && strcmp(argv[9], "-r") == 0){
    root_dir = argv[10];
    argc = 9;
  }
  if(read_args(argc, argv, &port, &thread_pool_size, &q_size, &block_size) == -1){
    cout << "Wrong arguments!" << endl;
    cout << "usage: dataServer -p <port> -s <thread_pool_size> -q <queue_size> -b <block_size> [-r <root>]" << endl;
    return -1;
  }
  set_server_root(root_dir);
  signal(SIGPIPE, SIG_IGN);

  cout << "Server's parameters are:" << endl;
  cout << "port: " << port << endl;
  cout << "thread_pool_size: " << thread_pool_size << endl;
  cout << "queue_size: " << q_size << endl;
  cout << "Block_size: " << block_size << endl;
  cout << "root: " << root_dir << endl;

  busy = new int[thread_pool_size];
  for(int i = 0; i < thread_pool_size; i++){
    busy[i] = -1;
  }

  file_q = new q(q_size);

  int server_fd;

  struct sockaddr_in address;

  if(!create_listen(port, &server_fd, &address)){
    cout << "ERROR" << endl;
    return -1;
  }

  pthread_t threadPool[thread_pool_size];
  for(int i = 0; i < thread_pool_size; i++){
      int* index = new int();
      *index = i;
      pthread_create(&threadPool[i], NULL, thread_func_worker, index);
  }

  cout << "Server was successfully initialized..." << endl;
  cout << "Listening for connections to port " << port << endl;
  while(1){
    new_socket = create_connection(port, &server_fd, &address);
    if(new_socket < 0)
      continue;
    printf("Accepted connection from %s\n", inet_ntoa(address.sin_addr));
    pthread_t new_thread;
    int* sock = new int();
    *sock = new_socket;
    if(pthread_create(&new_thread, NULL, thread_func_comm, sock) != 0){
      close(new_socket);
      delete sock;
      continue;
    }
    pthread_detach(new_thread);
  }
  shutdown(server_fd, SHUT_RDWR);
  return 0;
}
