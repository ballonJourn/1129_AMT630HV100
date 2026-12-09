#ifndef QN_H
#define QN_H

#include <string>
#include "fpath.h"

using namespace std;

class q_node{
    private:
        q_node* next_node;
        int sock;
        fpath* file;
        bool last;
    public:
        q_node(int, fpath*);
        fpath* get_file();
        int get_sock();
        q_node* next();
        bool is_last();

        void set_last(bool);
        void set_next(q_node*);
};

#endif
