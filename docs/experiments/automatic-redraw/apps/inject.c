#include <X11/Xlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
/* Sends v[1] pointer motions to the largest window, one every v[2] microseconds. */
int main(int c,char**v){int n=atoi(v[1]),us=atoi(v[2]);Display*d=XOpenDisplay(0);Window r,p,*k;unsigned m;XQueryTree(d,DefaultRootWindow(d),&r,&p,&k,&m);Window w=0;for(unsigned i=0;i<m;i++){XWindowAttributes a;XGetWindowAttributes(d,k[i],&a);if(a.map_state==IsViewable&&a.width>400)w=k[i];}
for(int i=0;i<n;i++){XEvent e={.xmotion={.type=MotionNotify,.window=w,.root=DefaultRootWindow(d),.x=10+i%300,.y=20,.x_root=10,.y_root=20,.same_screen=1}};struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);XSendEvent(d,w,False,PointerMotionMask,&e);XFlush(d);printf("send %.6f\n",t.tv_sec+t.tv_nsec*1e-9);usleep(us);}}
