#ifndef FPATH_H
#define FPATH_H

#include <string>

using namespace std;

class fpath{
    private:
        string name;
        string path;
        int depth;
        fpath* parent;
        fpath* next;
        bool isDir;
        fpath* first;
    public:
        fpath(string);
        fpath(string, string, int, fpath*, bool);
        string get_name();
        string get_path();
        int get_depth();
        fpath* get_parent();
        fpath* get_next();
        bool get_isDir();
        fpath* get_first();

        void set_name(string);
        void deepen();
        void up();
        void set_parent(fpath*);
        void set_next(fpath*);
        void is_dir(bool);
        void set_first(fpath*);
};

#endif
