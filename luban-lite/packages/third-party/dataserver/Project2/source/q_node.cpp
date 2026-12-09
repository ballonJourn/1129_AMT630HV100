#include "../header/q_node.h"
#include "../header/aux.h"

using namespace std;

q_node::q_node(int sock, fpath* file){
    this->sock = sock;
    this->file = file;
    this->last = false;

    this->next_node = NULL;
}

fpath* q_node::get_file(){
    return this->file;
}

int q_node::get_sock(){
    return this->sock;
}

q_node* q_node::next(){
    return this->next_node;
}

void q_node::set_next(q_node* node){
    this->next_node = node;
}

void q_node::set_last(bool value){
    this->last = value;
}
