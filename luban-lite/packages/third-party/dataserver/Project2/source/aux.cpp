#include "../header/aux.h"
#include <dirent.h>
using namespace std;

static string g_root = ".";

void set_server_root(string root){
    while(root.size() > 1 && root[root.size()-1] == '/')
        root.erase(root.size()-1);
    g_root = root.empty() ? "." : root;
}

string resolve_request(string req){
    string out = (g_root == ".") ? "" : g_root;
    size_t i = 0;
    if(req.empty())
        return "";
    while(i < req.size()){
        size_t j = req.find('/', i);
        if(j == string::npos) j = req.size();
        string part = req.substr(i, j - i);
        i = j + 1;
        if(part.empty() || part == ".")
            continue;
        if(part == ".." || part.find('\\') != string::npos)
            return "";
        out += (out.empty() ? "" : "/") + part;
    }
    return out.empty() ? "" : out;
}

string client_path(string path){
    if(g_root != "." && path.compare(0, g_root.size() + 1, g_root + "/") == 0)
        return path.substr(g_root.size() + 1);
    return path;
}

void free_tree(fpath* node){
    fpath* current = node->get_first();
    while(current != NULL){
        fpath* next = current->get_next();
        free_tree(current);
        current = next;
    }
    delete node;
}

int create_listen(int port, int *server_fd, struct sockaddr_in *address){
    int opt = 1;

    if ((*server_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket failed");
        return -1;
    }

    if (setsockopt(*server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt))) {
        perror("setsockopt");
        return -1;
    }
    (*address).sin_family = AF_INET;
    (*address).sin_addr.s_addr = INADDR_ANY;
    (*address).sin_port = htons(port);

    if (bind(*server_fd, (struct sockaddr*)address, sizeof(*address)) < 0) {
        perror("bind failed");
        return -1;
    }
    if (listen(*server_fd, 3) < 0) {
        perror("listen");
        return -1;
    }

    return 1;
}

int create_connection(int port, int* server_fd, struct sockaddr_in* address){
    int new_socket;
    int addrlen = sizeof(*address);

    if ((new_socket = accept(*server_fd, (struct sockaddr*)address, (socklen_t*)&addrlen)) < 0) {
        perror("accept");
        return -1;
    }

    return new_socket;
}

int connect_to_server(int port, string ip, int* client_fd){
    int sock = 0;
    struct sockaddr_in serv_addr;

    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        printf("\n Socket creation error \n");
        return -1;
    }

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip.c_str(), &serv_addr.sin_addr) <= 0) {
        printf("\nInvalid address/ Address not supported \n");
        return -1;
    }

    if ((*client_fd = connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr))) < 0) {
        printf("\nConnection Failed \n");
        return -1;
    }

    return sock;
}

int read_args(int argc,char** argv,int* port, int* thread_pool_size, int* q_size, int* block_size){
    if(argc != 9)
        return -1;
    for(int i = 1; i < argc; i = i+2){
        if (strcmp(argv[i], "-p") == 0){
            *port = atoi(argv[i+1]);
        }else if(strcmp(argv[i], "-s") == 0){
            *thread_pool_size = atoi(argv[i+1]);
        }else if(strcmp(argv[i], "-q") == 0){
            *q_size = atoi(argv[i+1]);
        }else if(strcmp(argv[i], "-b") == 0){
            *block_size = atoi(argv[i+1]);
        }else{
            return -1;
        }
    }
    return 0;
}

int read_args_client(int argc,char** argv, int* port, string* ip,string* directory){
    if(argc != 7)
        return -1;

    for(int i = 1; i < argc; i = i+2){
        if (strcmp(argv[i], "-p") == 0){
            *port = atoi(argv[i+1]);
        }else if(strcmp(argv[i], "-i") == 0){
            *ip = string(argv[i+1]);
        }else if(strcmp(argv[i], "-d") == 0){
            *directory = string(argv[i+1]);
        }
    }
    return 0;
}

int get_files_info(char* path, fpath** parent, int depth){
    depth++;
    DIR *dir, *dir2;
    struct dirent *ent;
    string sub = path;

    fpath* prev = NULL;
    fpath* current;

    if ((dir = opendir(path)) != NULL) {
        while ((ent = readdir (dir)) != NULL) {
            if(strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;

            string name(ent->d_name);
            if((dir2 = opendir((sub+"/"+string(ent->d_name)).c_str())) != NULL){
                closedir(dir2);
                current = new fpath(sub+"/"+name, name, depth, *parent, true);
                get_files_info((char*)(sub+"/"+(ent->d_name)).c_str(), &current, depth);
            }else{
                current = new fpath(sub+"/"+name, name, depth, *parent, false);
            }

            if((*parent)->get_first() == NULL){
                (*parent)->set_first(current);
            }else{
                prev->set_next(current);
            }
            prev = current;
        }

        closedir (dir);
    } else {
        return -1;
    }
    return 1;

}

void printDirs(fpath* file){
    fpath* current = file->get_first();
    while(current != NULL){
        if(current->get_isDir() == true)
            printDirs(current);
        else{
        cout << current->get_depth() << " - " << current->get_parent()->get_path() << " - " << current->get_name() << " - " << "is DIR: " + to_string(current->get_isDir()) << endl;
        }
        current = current->get_next();
    }
}

void send_path(int sock, char* path){
    char buffer[512] = {'\0'};
    memcpy(buffer, path, strlen(path));
    cout << buffer << endl;

    if(send_data(sock,(char*)buffer, 512) == -1){
    	cout << "COULDN'T SEND PATH TO SERVER" << endl;
    }

}

char* get_path(int sock){
    char* buffer;
    string path = "";

    buffer = read_data(sock, 512);
    if(buffer == NULL){
        cout << "ERROR GETTING WANTED PATH" << endl;
        return NULL;
    }

    for(int i = 0; i < 512; i++){
        if(buffer[i] == '\0')
            break;
        path = path + buffer[i];
    }
    delete[] buffer;
    path = path + '\0';

    char* newPath = new char[path.size()];
    memcpy(newPath, (char*)path.c_str(), path.size());
    return newPath;

}

void get_info(int sock, int* block){
    char* buffer;
    buffer = read_data(sock, sizeof(int));
    if(buffer == NULL){
        cout << "ERROR GETTING BLOCK INFO" << endl;
        return;
    }
    memcpy(block, buffer, sizeof(int));
    delete[] buffer;
}

void send_info(int sock, int block){
    int* block_ptr = &block;
    if(send_data(sock, (char*)(block_ptr), sizeof(int)) == -1){
    	cout << "COULDN'T SEND BLOCK TO CLIENT" << endl;
    	return;
    }

}

void respond(int socket){
    char buf[4] = "}#%";
    send(socket, buf, 4, 0);
}

int wait_respond(int socket){
    char buf[4];
    int got = 0;
    while(got < 4){
        int n = read(socket, buf + got, 4 - got);
        if(n <= 0)
            return -1;
        got += n;
    }
    if(buf[0] != '}' || buf[1] != '#' || buf[2] != '%')
        return -1;
    return 0;
}

void send_files(int sock, fpath* file, int block){
    if(file->get_parent() == NULL)
        send_file(sock, file, block);

    fpath* current = file->get_first();
    while(current != NULL){
        send_file(sock, current, block);
        if(current->get_isDir() == true)
            send_files(sock, current, block);
        current = current->get_next();
    }
}

void send_file(int socket, fpath* file, int block){
    string path = file->get_path();
    int send_requests;
    if(file->get_isDir()){
        return;
    }
    FILE *f;
    f = fopen(path.c_str(), "rb");
    if(f == NULL){
        cout << "COULDN'T OPEN " << path << endl;
    }
    int size = 0;
    if(f != NULL){
        fseek(f,0,SEEK_END);
        size = ftell(f);
    }

    char info[512] = {'\0'};
    strncpy(info, client_path(path).c_str(), sizeof(info) - 1);

    if(send_data(socket,(char*)info, 512) == -1){
    	cout << "COULDN'T SEND PATH TO CLIENT" << endl;
    	if(f) fclose(f);
    	return;
    }
    char temp[sizeof(int)];
    memcpy(&temp, &size, sizeof(int));

    if(send_data(socket,(char*)temp, sizeof(int)) == -1){
    	cout << "COULDN'T SEND FILE SIZE TO CLIENT" << endl;
    	if(f) fclose(f);
    	return;
    }

    send_requests = (size + block - 1) / block;
    if(f != NULL)
        fseek(f, 0, SEEK_SET);
    char* buffer = new char[block];
    for(int i = 0; i < send_requests; i++){
        memset(buffer, 0, block);
        fseek(f,i*block, SEEK_SET);
        if(fread(buffer, 1, block, f) == 0){
            cout << "COULDN'T READ " << path << endl;
        }
        if(send_data(socket,(char*)buffer, block) == -1){
        	cout << "COULDN'T SEND PACKET TO CLIENT" << endl;
        	break;
        }

    }
    delete[] buffer;
    if(f != NULL)
        fclose(f);
}

int get_file(int sock, int block){
    char* buffer;
    char* bufferpath;
    int fileSize;
    int read_requests;
    string name = "";
    string path = "";

    bufferpath = read_data(sock, 512);
    if(bufferpath == NULL){
        return -1;
    }

    for(int i = 0; i < 512; i++){
        if(bufferpath[i] == '\0')
            break;
        path = path + bufferpath[i];
    }

    delete[] bufferpath;

    int i;
    for(i = path.size()-1; i > 0; i--){
        if(path[i] == '/')
            break;
    }
    name = path.substr(i+1, path.size()-1);
    path = path.substr(0, i);

    buffer = read_data(sock, sizeof(int));
    if(buffer == NULL){
        cout << "ERROR GETTING FILESIZE" <<  endl;
        return -1;
    }

    memcpy(&fileSize, buffer, sizeof(int));
    delete[] buffer;
    read_requests = (fileSize + block - 1) / block;

    FILE *f2;

    while(path[0] == '.'){
        int pos = 0;
        while(path[pos] == '.'){
            pos++;
        }
        path.replace(0,pos+1, "");
    }

    path = "results/" + path;
    if((f2 = fopen((char*)(path + "/" + name).c_str(), "rb"))){
        fclose(f2);
        remove((path + "/" + name).c_str());
    }

    createDirs(path);

    f2 = fopen((char*)(path + "/" + name).c_str(), "wb");

    for(int i = 0; i < read_requests; i++){
        char* b;
        b = read_data(sock, block);
        if(b == NULL){
            cout << "MISSED PACKET - EXITING" << endl;
            return -1;
        }

        int left = fileSize - i*block;
        int len = left < block ? left : block;
        fwrite(b, len, 1, f2);
        delete[] b;
    }
    fclose(f2);
    cout << "Received: " << path + "/" + name << endl;
    return 1;
}

void createDirs(string path){
    int counter = 0;
    char wanted = '/';
    for(int i = 0; i< (int)(path.length()); i++){
        if(path[i] == wanted)
            counter++;
    }
    int pos[counter];
    int index = 0;
    for(int i = 0; i< (int)(path.length()); i++){
        if(path[i] == wanted){
            pos[index] = i;
            index++;
        }

    }

    struct stat buf;
    for(int i = 0; i < counter; i++){
        string newpath = path.substr(0,pos[i]);

        if(stat((char*)newpath.c_str(), &buf) == -1){
            mkdir((char*)newpath.c_str(), 0700);
        }
    }

    if(stat((char*)path.c_str(), &buf) == -1){
        mkdir((char*)path.c_str(), 0700);
    }
}

void push_entries(int socket ,q** file_q_ptr, fpath* file, pthread_mutex_t& lock, pthread_mutex_t& full, pthread_mutex_t& empty, pthread_mutex_t& print,pthread_cond_t& emp, pthread_cond_t& f, pthread_t id){
    fpath* current = file->get_first();
    while(current != NULL){
        if(current->get_isDir() == true)
            push_entries(socket, file_q_ptr, current, lock, full, empty, print, emp, f, id);
        else{
            push_entry(socket, file_q_ptr, current, lock, full, empty, print, emp, f, id);
        }
        current = current->get_next();
    }
}

void push_entry(int socket, q** file_q_ptr, fpath* file, pthread_mutex_t& lock, pthread_mutex_t& full, pthread_mutex_t& empty, pthread_mutex_t& print,pthread_cond_t& emp, pthread_cond_t& f, pthread_t id){
    q_node* new_entry = new q_node(socket, new fpath(file->get_path(), file->get_name(), file->get_depth(), NULL, false));
    pthread_mutex_lock(&full);
    while(1){
        pthread_mutex_lock(&lock);
        if((*file_q_ptr)->size() == (*file_q_ptr)->capacity()){
            pthread_mutex_unlock(&lock);
            pthread_cond_wait(&f,&full);
        }else{
            pthread_mutex_unlock(&lock);
            break;
        }
    }
    pthread_mutex_unlock(&full);
    pthread_mutex_lock(&lock);
    pthread_mutex_lock(&print);
    cout << "[Thread: " << id << "]: Adding file " << new_entry->get_file()->get_path() << " to the queue..." << endl;
    pthread_mutex_unlock(&print);
    (*file_q_ptr)->push(new_entry);
    pthread_mutex_unlock(&lock);
    pthread_cond_broadcast(&emp);

}

void work(q_node* entry, int block){
    int socket = entry->get_sock();
    fpath* file = entry->get_file();
    send_file(socket, file, block);
}

bool is_busy(q_node* entry, int* busy, int size){
    if(entry == NULL){
        cout << "RIP" << endl;
    }

    int sock = entry->get_sock();
    for(int i = 0; i < size; i++){
        if(busy[i] == sock)
            return true;
    }

    return false;

}

void printq(q* files){
    cout << "~QUEUE PRINT~" << endl;
    while(files->front() != NULL){
        string entry = files->front()->get_file()->get_name();
        cout << entry << endl;
        files->pop();
    }
    cout <<"~~~~~~~~~~~~~~~~~~" << endl;
}

void num_of_files(int* counter, fpath* file){
    fpath* current = file->get_first();
    while(current != NULL){
        if(current->get_isDir() == true)
            num_of_files(counter, current);
        else{
            *counter = *counter + 1;
        }
        current = current->get_next();
    }

}

void set_max_in_comm_vector(int sock, int counter, vector<std::array<int, 3>>* vec){
    int i;
    for(i = 0; i < (int)(vec->size()); i++){
        if((*vec)[i][0] == sock){
            (*vec)[i][1] = counter;
            break;
        }
    }
    return;
}

char* read_data(int sock, int size){
    int read_bytes = 0;
    int total_bytes = 0;

    char* b = new char[size]();
    for(int i = 0; i < size; i++){
        b[i] = '\0';
    }

    while(total_bytes < size){
        read_bytes = read(sock, b+total_bytes, size - total_bytes);

        if (read_bytes == -1 || read_bytes == 0)
        {
            return NULL;
        }
        total_bytes += read_bytes;
    }
    respond(sock);
    return b;
}

int send_data(int sock, char* buf, int size){
    int sent_bytes = 0;
    int total_bytes = 0;
    while(total_bytes < size){
        sent_bytes = send(sock, buf+total_bytes, size - total_bytes, MSG_NOSIGNAL);
        if (sent_bytes <= 0)
        {
            return -1;
        }
        total_bytes += sent_bytes;
    }
    if(wait_respond(sock) != 0)
        return -1;
    return 1;
}
