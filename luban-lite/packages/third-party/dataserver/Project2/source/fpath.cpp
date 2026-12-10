#include "../header/fpath.h"

fpath::fpath(string name){
            this->name = name;
            this->path = name;
            this->depth = 0;
            this->parent = NULL;
            this->next = NULL;
            this->isDir = true;
            this->first = NULL;
        }

fpath::fpath(string path, string name, int depth, fpath* parent, bool isDir){
            this->name = name;
            this->path = path;
            this->depth = depth;
            this->parent = parent;
            this->next = NULL;
            this->isDir = isDir;
            this->first = NULL;
        }

string fpath::get_name(){
    return this->name;
}

string fpath::get_path(){
    return this->path;
}

int fpath::get_depth(){
    return this->depth;
}

fpath* fpath::get_parent(){
    return this->parent;
}

fpath* fpath::get_next(){
    return this->next;
}

bool fpath::get_isDir(){
    return this->isDir;
}

fpath* fpath::get_first(){
    if(this->isDir == true){
        return this->first;
    }
    else{
        return NULL;
    }
}

void fpath::set_name(string name){
    this->name = name;
}

void fpath::deepen(){
    this->depth = this->depth + 1;
}

void fpath::up(){
    this->depth = this->depth - 1;
}

void fpath::set_parent(fpath* parent){
    this->parent = parent;
}

void fpath::set_next(fpath* next){
    this->next = next;
}

void fpath::is_dir(bool isDir){
    this->isDir = isDir;
}

void fpath::set_first(fpath* first){
    this->first = first;
}
