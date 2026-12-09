#include "../header/aux.h"

using namespace std;

int main(int argc, char** argv)
{
    int sock = 0, client_fd;
    int block_size;
    int port;
    string dir, ip;

    read_args_client(argc, argv, &port, &ip, &dir);
    cout << "Client's parameters are:" << endl;
    cout << "ServerIP: " << ip << endl;
    cout << "port: " << port << endl;
    cout << "directory: " << dir << endl << endl;

    cout << "Connecting to " << ip << " on port " << port << endl;

    sock = connect_to_server(port, ip, &client_fd);
    if(sock < 0)
        return 1;

    get_info(sock,&block_size);

    send_path(sock, (char*)dir.c_str());

    while(get_file(sock,block_size) == 1);

    cout << "CONNECTION CLOSED" << endl;
    close(sock);
    return 0;
}
