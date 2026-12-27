#ifndef _XSHM_H_
#define _XSHM_H_

#include <X11/Xfuncproto.h>
#include <X11/Xlib.h>
#include <X11/extensions/shm.h>

typedef unsigned long ShmSeg;

typedef struct {
    ShmSeg shmseg;
    int shmid;
    char* shmaddr;
    Bool readOnly;
} XShmSegmentInfo;

_XFUNCPROTOBEGIN

extern Bool XShmQueryExtension(Display*);
extern int XShmGetEventBase(Display*);
extern Bool XShmQueryVersion(Display*, int*, int*, Bool*);
extern int XShmPixmapFormat(Display*);
extern Status XShmAttach(Display*, XShmSegmentInfo*);
extern Status XShmDetach(Display*, XShmSegmentInfo*);
extern Status XShmPutImage(Display*, Drawable, GC, XImage*, int, int, int, int,
                           unsigned int, unsigned int, Bool);
extern Status XShmGetImage(Display*, Drawable, XImage*, int, int, unsigned long);
extern XImage* XShmCreateImage(Display*, Visual*, unsigned int, int, char*,
                               XShmSegmentInfo*, unsigned int, unsigned int);
extern Pixmap XShmCreatePixmap(Display*, Drawable, char*, XShmSegmentInfo*,
                               unsigned int, unsigned int, unsigned int);

_XFUNCPROTOEND

#endif /* _XSHM_H_ */
