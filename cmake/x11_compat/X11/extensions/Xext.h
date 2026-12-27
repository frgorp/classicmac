#ifndef _XEXT_H_
#define _XEXT_H_

#include <X11/Xfuncproto.h>
#include <X11/Xlib.h>

_XFUNCPROTOBEGIN

typedef int (*XextErrorHandler)(Display*, _Xconst char*, _Xconst char*);
extern XextErrorHandler XSetExtensionErrorHandler(XextErrorHandler);
extern int XMissingExtension(Display*, _Xconst char*);

_XFUNCPROTOEND

#endif /* _XEXT_H_ */
