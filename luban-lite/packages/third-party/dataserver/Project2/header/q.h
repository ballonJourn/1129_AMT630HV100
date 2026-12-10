#ifndef Q_H
#define Q_H

#include <string>
#include "fpath.h"
#include "q_node.h"

using namespace std;

class q{
    private:
        q_node* front_node;
        q_node* back_node;
        int capacityq;
        int sizeq;
    public:
        q(int);
        q_node* front();
        q_node* back();
        int size();
        int capacity();
        bool empty();

        void pop();
        void push(q_node*);

};

#endif
