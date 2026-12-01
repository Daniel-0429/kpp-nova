#include <stdio.h>
__attribute__((constructor)) static void ci(void){
    FILE *f=fopen("/mnt/us/kpp/initprobe.log","a");
    if(f){fputs("initprobe ctor ran\n",f);fclose(f);}
}
void dummy_sym(void){return;}
