/*
 * See LICENSE file for copyright and license details.
 */

#include <sys/wait.h>
#include <poll.h>
#include <locale.h>
#include <time.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/Xlib.h>
#include <X11/Xproto.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/Xft/Xft.h>

#include "arg.h"

/* XEMBED messages */
#define XEMBED_EMBEDDED_NOTIFY          0
#define XEMBED_WINDOW_ACTIVATE          1
#define XEMBED_WINDOW_DEACTIVATE        2
#define XEMBED_REQUEST_FOCUS            3
#define XEMBED_FOCUS_IN                 4
#define XEMBED_FOCUS_OUT                5
#define XEMBED_FOCUS_NEXT               6
#define XEMBED_FOCUS_PREV               7
/* 8-9 were used for XEMBED_GRAB_KEY/XEMBED_UNGRAB_KEY */
#define XEMBED_MODALITY_ON              10
#define XEMBED_MODALITY_OFF             11
#define XEMBED_REGISTER_ACCELERATOR     12
#define XEMBED_UNREGISTER_ACCELERATOR   13
#define XEMBED_ACTIVATE_ACCELERATOR     14

/* Details for  XEMBED_FOCUS_IN: */
#define XEMBED_FOCUS_CURRENT            0
#define XEMBED_FOCUS_FIRST              1
#define XEMBED_FOCUS_LAST               2

/* Macros */
#define MAX(a, b)               ((a) > (b) ? (a) : (b))
#define MIN(a, b)               ((a) < (b) ? (a) : (b))
#define LENGTH(x)               (sizeof((x)) / sizeof(*(x)))
#define CLEANMASK(mask)         (mask & ~(numlockmask | LockMask))
#define TEXTW(x)                (textnw(x, strlen(x)) + dc.font.height)

/* frames: minimum frame size, maximum number of frames, off-screen x for hidden clients */
#define MINFRAME                40
#define MAXFRAMES               64
#define HIDEX                   (-30000)

enum { ColFG, ColBG, ColLast };       /* color */
enum { WMProtocols, WMDelete, WMName, WMState, WMPid, WMFullscreen,
       XEmbed, WMLast }; /* default atoms */

typedef union {
	int i;
	const void *v;
} Arg;

typedef struct {
	unsigned int mod;
	KeySym keysym;
	const char *cmd;
} PrefixKey;

typedef struct {
	int x, y, w, h;
	XftColor norm[ColLast];
	XftColor sel[ColLast];
	XftColor urg[ColLast];
	Drawable drawable;
	GC gc;
	struct {
		int ascent;
		int descent;
		int height;
		XftFont *xfont;
	} font;
} DC; /* draw context */

typedef struct Frame Frame;

typedef struct {
	char name[256];
	Window win;
	int tabx;
	Bool urgent;
	Bool closed;
	Frame *frame;               /* frame displaying this client, or NULL */
	int gx, gy, gw, gh;         /* last geometry configured on the client */
} Client;

/* BSP frame tree: leaves are frames, internal nodes split their rect */
enum { SplitStacked, SplitSide };           /* top/bottom, left/right */
enum { DirLeft, DirRight, DirUp, DirDown };

struct Frame {
	Frame *parent;
	Frame *child[2];            /* both NULL for a leaf */
	int dir;                    /* SplitStacked or SplitSide (internal) */
	int ratio;                  /* size of child[0] in permille (internal) */
	Client *client;             /* leaf: displayed client or NULL */
	int x, y, w, h;             /* rect computed by arrangeframe() */
};

/* undo/redo of frame layouts */
#define MAXUNDO                 20
typedef struct {
	int leaf;                   /* 1 for a frame, 0 for a split */
	int dir, ratio;             /* split */
	Window win;                 /* frame: shown window or None */
} SnapNode;
typedef struct {
	int n;
	SnapNode *nodes;            /* preorder */
	int cur;                    /* index of the current frame among leaves */
} Snap;

/* function declarations */
static void buttonpress(const XEvent *e);
static void cleanup(void);
static void clientmessage(const XEvent *e);
static void configurenotify(const XEvent *e);
static void configurerequest(const XEvent *e);
static void createnotify(const XEvent *e);
static void destroynotify(const XEvent *e);
static void die(const char *errstr, ...);
static void drawbar(void);
static void drawtext(const char *text, XftColor col[ColLast]);
static void *ecalloc(size_t n, size_t size);
static void *erealloc(void *o, size_t size);
static void expose(const XEvent *e);
static void focusin(const XEvent *e);
static void fullscreen(const Arg *arg);
static void exec_command(const char *cmd);
static void changedir(const char *path);
static void grabprefix(Window w);
static Bool ismodifierkey(KeySym keysym);
static void sendprefixkey(void);
static void shellspawn(const char *line);
static void showmsg(const char *msg);
static void banish(void);
static void setprefix(const char *spec);
static int getclient(Window w);
static XftColor getcolor(const char *colstr);
static Bool gettextprop(Window w, Atom atom, char *text, unsigned int size);
static void initfont(const char *fontstr);
static Bool isprotodel(Client *c);
static void keypress(const XEvent *e);
static void endinput(void);
static int getcompletions(const char *action, const char *word, char *lcp,
                          size_t size);
static void execinput(const char *line, Bool shell);
static void inputcomplete(void);
static void inputkeypress(const XEvent *e, KeySym keysym);
static void killclient(Client *c);
static void manage(Window win);
static void maprequest(const XEvent *e);
static void placeclient(Client *c, int x, int y, int w, int h);
static void propertynotify(const XEvent *e);
static void rotate(const Arg *arg);
static void selectnamed(const char *arg);
static void run(void);
static void startinput(const char *prefill, Bool shell);
static void windows(const Arg *arg);
static void redisplay(const Arg *arg);
static void lastmsg(const Arg *arg);
static void showhelp(const Arg *arg);
static void showinfo(const Arg *arg);
static void showversion(const Arg *arg);
static void drawpopup(void);
static void msgstart(void);
static int msgtimeout(void);
static void msgexpire(void);
static void addadopt(pid_t pid);
static void adoptscan(void);
static Bool getwinpid(Window w, long *pid);
static void hidepopup(void);
static void addhistory(const char *s);
static void sendxembed(Client *c, long msg, long detail, long d1, long d2);
static void setcmd(int argc, char *argv[], int);
static void setup(void);
static void spawn(const Arg *arg);
static int textnw(const char *text, unsigned int len);
static void unmanage(int c);
static void unmapnotify(const XEvent *e);
static void updatenumlockmask(void);
static void updatetitle(int c);
static int xerror(Display *dpy, XErrorEvent *ee);
static void xsettitle(Window w, const char *str);
static void xsetpid(void);

/* frames and focus */
static void arrange(void);
static void arrangeframe(Frame *f, int x, int y, int w, int h);
static void drawborders(void);
static void refocus(void);
static int framebw(void);
static void selectclient(Client *c);
static void focusframe(Frame *f);
static void setframeclient(Frame *f, Client *c);
static void splitframe(int dir);
static void removeframe(void);
static void onlyframe(void);
static void blankframe(void);
static void focusnextframe(int d);
static void focuslastframe(void);
static void focusdir(int dir);
static Frame *newframe(Frame *parent);
static void freeframes(Frame *f, Frame *keep);
static int collectleaves(Frame *f, Frame **v, int n);
static Client *cursel(void);
static int curidx(void);
static Frame *neighbor(int dir);
static void exchangedir(int dir);
static void swapframe(void);
static void swapframes(Frame *a, Frame *b);
static void pushundo(void);
static void undo(void);
static void redo(void);
static void restore(const Snap *s);
static void snapshot(Snap *s);
static void stackpush(Snap *st, int *n, const Snap *s);
static void stackclear(Snap *st, int *n);
static void startmode(int m);
static void endmode(void);
static void modekeypress(KeySym keysym, unsigned int state);
static void resizeframe(int dir);
static void showframenums(int m);
static void hidefnums(void);
static void drawnum(int i);
static Bool fnumexpose(Window w);
static const char *modelabel(void);

/* variables */
static int screen;
static void (*handler[LASTEvent]) (const XEvent *) = {
	[ButtonPress] = buttonpress,
	[ClientMessage] = clientmessage,
	[ConfigureNotify] = configurenotify,
	[ConfigureRequest] = configurerequest,
	[CreateNotify] = createnotify,
	[UnmapNotify] = unmapnotify,
	[DestroyNotify] = destroynotify,
	[Expose] = expose,
	[FocusIn] = focusin,
	[KeyPress] = keypress,
	[MapRequest] = maprequest,
	[PropertyNotify] = propertynotify,
};
static int bh, obh, wx, wy, ww, wh;
static unsigned int numlockmask;
static Bool running = True, nextfocus, doinitspawn = True,
            fillagain = False, closelastclient = False,
            killclientsfirst = False;
static Display *dpy;
static DC dc;
static Atom wmatom[WMLast];
static Window root, win;
static Client **clients;
static int nclients;
static Frame *rootframe, *curframe, *lastframe;
static Client *lastclient;     /* previously focused window, for "other" */
static Client *focused;        /* client that currently has XEMBED focus */

static Snap undostack[MAXUNDO], redostack[MAXUNDO];
static int nundo, nredo;

/* modal input: frame select (fselect) and resize */
enum { ModeNone, ModeFselect, ModeResize };
#define RESIZESTEP              25      /* permille of the split per key */
static int mode = ModeNone;
static Bool modepushed;
static int fnummode;               /* 0 hidden, 1 all frames, 2 current frame */
static Window fnumwin[MAXFRAMES];
static char fnumlbl[MAXFRAMES][16];
static unsigned long framenorm, framesel;
static int (*xerrorxlib)(Display *, XErrorEvent *);
static int cmd_append_pos;
static Bool prefixpending = False;
static Bool inputmode = False;
static Bool inputshell = False;
static Bool showlist = False;
static char inputbuf[BUFSIZ];
static char msgbuf[BUFSIZ];
static Bool hasmsg = False;
static int nhistory, histpos;
static int inputcursor;
static char winid[64];
static Window popwin;
static Bool showpop = False;
static char popbuf[4096];

/* Direct children spawned by tabbed whose top-level windows should be
 * reparented into tabbed if the app did not embed itself. */
#define MAX_ADOPT      16
#define ADOPT_TRIES    40          /* 40 * 250ms = 10s */
#define ADOPT_INTERVAL 250         /* milliseconds */
typedef struct {
	pid_t pid;
	int tries;
} Adopt;
static Adopt adopt[MAX_ADOPT];
static int nadopt;

/* msgwait: messages and popups auto-hide after msgwait seconds (0 = never) */
static struct timespec msgdeadline;
static Bool msgtimer = False;
static char **cmd;
static char *wmname = "bedfehs";
static const char *geometry;

char *argv0;

/* configuration, allows nested code to access above variables */
#include "config.h"

/* runtime prefix key (initialized from config.h, changeable via :escape) */
static unsigned int prefix_mod = PREFIX_MOD;
static KeySym prefix_key = PREFIX_KEY;

static char *history[INPUT_MAX_HISTORY];

void
buttonpress(const XEvent *e)
{
	const XButtonPressedEvent *ev = &e->xbutton;
	Frame *v[MAXFRAMES];
	int i, n, c;
	Arg arg;

	if ((c = getclient(ev->window)) > -1) {
		/* click inside a window: focus its frame and pass the click on */
		if (clients[c]->frame)
			focusframe(clients[c]->frame);
		XAllowEvents(dpy, ReplayPointer, CurrentTime);
		return;
	}
	if (ev->window == win && ev->y >= bh) {
		/* click on a frame border or an empty frame */
		n = collectleaves(rootframe, v, 0);
		for (i = 0; i < n; i++) {
			if (ev->x >= v[i]->x && ev->x < v[i]->x + v[i]->w &&
			    ev->y >= v[i]->y && ev->y < v[i]->y + v[i]->h) {
				focusframe(v[i]);
				break;
			}
		}
		return;
	}
	if (!showlist || ev->y < 0 || ev->y > bh || ev->x < 0)
		return;

	for (i = 0; i < nclients; i++) {
		if (clients[i]->tabx > ev->x) {
			switch (ev->button) {
			case Button1:
				selectclient(clients[i]);
				break;
			case Button2:
				selectclient(clients[i]);
				killclient(clients[i]);
				break;
			case Button4: /* FALLTHROUGH */
			case Button5:
				arg.i = ev->button == Button4 ? -1 : 1;
				rotate(&arg);
				break;
			}
			break;
		}
	}
}

void
cleanup(void)
{
	int i;

	for (i = nclients - 1; i >= 0; i--) {
		killclient(clients[i]);
		XReparentWindow(dpy, clients[i]->win, root, 0, 0);
		unmanage(i);
	}
	free(clients);
	clients = NULL;
	freeframes(rootframe, NULL);
	rootframe = curframe = lastframe = NULL;
	stackclear(undostack, &nundo);
	stackclear(redostack, &nredo);
	for (i = 0; i < MAXFRAMES; i++)
		if (fnumwin[i])
			XDestroyWindow(dpy, fnumwin[i]);

	for (i = 0; i < nhistory; i++)
		free(history[i]);
	nhistory = 0;

	XFreePixmap(dpy, dc.drawable);
	XFreeGC(dpy, dc.gc);
	XDestroyWindow(dpy, win);
	XSync(dpy, False);
	free(cmd);
}

void
clientmessage(const XEvent *e)
{
	const XClientMessageEvent *ev = &e->xclient;

	if (ev->message_type == wmatom[WMProtocols] &&
	    ev->data.l[0] == wmatom[WMDelete]) {
		if (nclients > 1 && killclientsfirst) {
			killclient(cursel());
			return;
		}
		running = False;
	}
}

void
configurenotify(const XEvent *e)
{
	const XConfigureEvent *ev = &e->xconfigure;

	if (ev->window == win && (ev->width != ww || ev->height != wh)) {
		ww = ev->width;
		wh = ev->height;
		XFreePixmap(dpy, dc.drawable);
		dc.drawable = XCreatePixmap(dpy, root, ww, wh,
		              DefaultDepth(dpy, screen));

		if (!obh && (wh <= bh)) {
			obh = bh;
			bh = 0;
		} else if (!bh && (wh > obh)) {
			bh = obh;
			obh = 0;
		}

		arrange();
		XSync(dpy, False);
	}
}

void
configurerequest(const XEvent *e)
{
	const XConfigureRequestEvent *ev = &e->xconfigurerequest;
	int c;

	/* managed clients always get the geometry of their frame */
	if ((c = getclient(ev->window)) > -1) {
		clients[c]->gw = clients[c]->gh = -1;
		arrange();
	}
}

void
createnotify(const XEvent *e)
{
	const XCreateWindowEvent *ev = &e->xcreatewindow;

	if (ev->window != win && getclient(ev->window) < 0)
		manage(ev->window);
}

void
destroynotify(const XEvent *e)
{
	const XDestroyWindowEvent *ev = &e->xdestroywindow;
	int c;

	if ((c = getclient(ev->window)) > -1)
		unmanage(c);
}

void
die(const char *errstr, ...)
{
	va_list ap;

	va_start(ap, errstr);
	vfprintf(stderr, errstr, ap);
	va_end(ap);
	exit(EXIT_FAILURE);
}

void
drawbar(void)
{
	XftColor *col;
	int c;
	char label[300];
	char prompt[2 * BUFSIZ + 4];
	char *name = NULL;

	if (inputmode || hasmsg) {
		if (inputmode)
			snprintf(prompt, sizeof(prompt), "%s%.*s_%s",
			         inputshell ? "/bin/sh -c " : ":",
			         inputcursor, inputbuf, inputbuf + inputcursor);
		else
			snprintf(prompt, sizeof(prompt), "%s", msgbuf);
		dc.x = 0;
		dc.w = ww;
		drawtext(prompt, dc.norm);
		XCopyArea(dpy, dc.drawable, win, dc.gc, 0, 0, ww, bh, 0, 0);
		XSync(dpy, False);

		return;
	}

	if (mode != ModeNone) {
		dc.x = 0;
		dc.w = ww;
		drawtext(modelabel(), dc.norm);
		XCopyArea(dpy, dc.drawable, win, dc.gc, 0, 0, ww, bh, 0, 0);
		XSync(dpy, False);
		return;
	}

	if (nclients == 0) {
		dc.x = 0;
		dc.w = ww;
		XFetchName(dpy, win, &name);
		drawtext(name ? name : "", dc.norm);
		if (name)
			XFree(name);
		XCopyArea(dpy, dc.drawable, win, dc.gc, 0, 0, ww, bh, 0, 0);
		XSync(dpy, False);

		return;
	}

	if (!showlist) {
		dc.x = 0;
		dc.w = ww;
		if (cursel())
			drawtext(cursel()->name, dc.norm);
		else
			drawtext(NULL, dc.norm);
		XCopyArea(dpy, dc.drawable, win, dc.gc, 0, 0, ww, bh, 0, 0);
		XSync(dpy, False);

		return;
	}

	dc.x = 0;
	for (c = 0; c < nclients; c++) {
		snprintf(label, sizeof(label), "%d%s%s", c,
		         clients[c] == cursel() ? "*" :
		         clients[c]->frame ? "+" : "-",
		         clients[c]->name);
		if (dc.x >= ww) {
			clients[c]->tabx = ww;
			continue;
		}
		dc.w = MIN(TEXTW(label), ww - dc.x);
		col = clients[c] == cursel() ? dc.sel :
		      clients[c]->urgent ? dc.urg : dc.norm;
		drawtext(label, col);
		dc.x += dc.w;
		clients[c]->tabx = dc.x;
	}
	if (dc.x < ww) {
		dc.w = ww - dc.x;
		drawtext(NULL, dc.norm);
	}
	XCopyArea(dpy, dc.drawable, win, dc.gc, 0, 0, ww, bh, 0, 0);
	XSync(dpy, False);
}

void
drawtext(const char *text, XftColor col[ColLast])
{
	int i, j, x, y, h, len, olen;
	char buf[256];
	XftDraw *d;
	XRectangle r = { dc.x, dc.y, dc.w, dc.h };

	XSetForeground(dpy, dc.gc, col[ColBG].pixel);
	XFillRectangles(dpy, dc.drawable, dc.gc, &r, 1);
	if (!text)
		return;

	olen = strlen(text);
	h = dc.font.ascent + dc.font.descent;
	y = dc.y + (dc.h / 2) - (h / 2) + dc.font.ascent;
	x = dc.x + barpadding_x;

	/* shorten text if necessary */
	for (len = MIN(olen, sizeof(buf));
		len && textnw(text, len) > dc.w - 2 * barpadding_x; len--);

	if (!len)
		return;

	memcpy(buf, text, len);
	if (len < olen) {
		for (i = len, j = strlen(titletrim); j && i;
		     buf[--i] = titletrim[--j])
			;
	}

	d = XftDrawCreate(dpy, dc.drawable, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen));
	XftDrawStringUtf8(d, &col[ColFG], dc.font.xfont, x, y, (XftChar8 *) buf, len);
	XftDrawDestroy(d);
}

void *
ecalloc(size_t n, size_t size)
{
	void *p;

	if (!(p = calloc(n, size)))
		die("%s: cannot calloc\n", argv0);
	return p;
}

void *
erealloc(void *o, size_t size)
{
	void *p;

	if (!(p = realloc(o, size)))
		die("%s: cannot realloc\n", argv0);
	return p;
}

void
expose(const XEvent *e)
{
	const XExposeEvent *ev = &e->xexpose;

	if (ev->count == 0 && win == ev->window) {
		drawbar();
		drawborders();
	}
	else if (ev->count == 0 && popwin == ev->window)
		drawpopup();
	else if (ev->count == 0)
		fnumexpose(ev->window);
}

void
refocus(void)
{
	Client *c = cursel();
	XWMHints *wmh;
	char buf[BUFSIZ] = "bedfehs-"VERSION" ::";
	size_t i, n;

	if (focused && focused != c) {
		sendxembed(focused, XEMBED_WINDOW_DEACTIVATE, 0, 0, 0);
		sendxembed(focused, XEMBED_FOCUS_OUT, 0, 0, 0);
		lastclient = focused;
	}
	focused = c;

	if (!c) {
		/* empty frame: keyboard goes to tabbed itself */
		if (nclients == 0) {
			cmd[cmd_append_pos] = NULL;
			for (i = 0, n = strlen(buf); cmd[i] && n < sizeof(buf); i++)
				n += snprintf(&buf[n], sizeof(buf) - n, " %s", cmd[i]);
			xsettitle(win, buf);
			XRaiseWindow(dpy, win);
		}
		XSetInputFocus(dpy, win, RevertToParent, CurrentTime);
	} else {
		XRaiseWindow(dpy, c->win);
		XSetInputFocus(dpy, c->win, RevertToParent, CurrentTime);
		sendxembed(c, XEMBED_FOCUS_IN, XEMBED_FOCUS_CURRENT, 0, 0);
		sendxembed(c, XEMBED_WINDOW_ACTIVATE, 0, 0, 0);
		xsettitle(win, c->name);

		if (c->urgent && (wmh = XGetWMHints(dpy, c->win))) {
			wmh->flags &= ~XUrgencyHint;
			XSetWMHints(dpy, c->win, wmh);
			c->urgent = False;
			XFree(wmh);

			/*
			 * gnome-shell will not stop notifying us about urgency,
			 * if we clear only the client hint and don't clear the
			 * hint from the main container window
			 */
			if ((wmh = XGetWMHints(dpy, win))) {
				wmh->flags &= ~XUrgencyHint;
				XSetWMHints(dpy, win, wmh);
				XFree(wmh);
			}
		}
	}

	drawborders();
	drawbar();
	XSync(dpy, False);
}

void
focusin(const XEvent *e)
{
	const XFocusChangeEvent *ev = &e->xfocus;
	int dummy;
	Window cur;

	if (ev->mode != NotifyUngrab) {
		XGetInputFocus(dpy, &cur, &dummy);
		if (cur == win)
			refocus();
	}
}

/* sdorfehs select: focus the frame already showing c, else show c in the current frame */
void
selectclient(Client *c)
{
	if (!c)
		return;
	if (c->frame) {
		focusframe(c->frame);
		return;
	}
	setframeclient(curframe, c);
	arrange();
	refocus();
}

void
focusframe(Frame *f)
{
	if (!f || f == curframe)
		return;
	lastframe = curframe;
	curframe = f;
	refocus();
}

/* A client is displayed in at most one frame. */
void
setframeclient(Frame *f, Client *c)
{
	if (c && c->frame && c->frame != f)
		c->frame->client = NULL;
	if (f->client)
		f->client->frame = NULL;
	f->client = c;
	if (c)
		c->frame = f;
}

Client *
cursel(void)
{
	return curframe ? curframe->client : NULL;
}

int
curidx(void)
{
	Client *c = cursel();

	return c ? getclient(c->win) : -1;
}

int
framebw(void)
{
	return rootframe && rootframe->child[0] ? frameborder : 0;
}

Frame *
newframe(Frame *parent)
{
	Frame *f = ecalloc(1, sizeof *f);

	f->parent = parent;
	return f;
}

/* Free every frame below f except keep (a leaf, which is kept intact). */
void
freeframes(Frame *f, Frame *keep)
{
	if (!f || f == keep)
		return;
	freeframes(f->child[0], keep);
	freeframes(f->child[1], keep);
	if (f->client && f->client->frame == f)
		f->client->frame = NULL;
	if (f == lastframe)
		lastframe = NULL;
	free(f);
}

int
collectleaves(Frame *f, Frame **v, int n)
{
	if (!f)
		return n;
	if (!f->child[0]) {
		if (n < MAXFRAMES)
			v[n++] = f;
		return n;
	}
	n = collectleaves(f->child[0], v, n);
	return collectleaves(f->child[1], v, n);
}

void
arrangeframe(Frame *f, int x, int y, int w, int h)
{
	int s, fb = framebw();

	f->x = x;
	f->y = y;
	f->w = w;
	f->h = h;
	if (!f->child[0]) {
		if (f->client)
			placeclient(f->client, x + fb, y + fb,
			            w - 2 * fb, h - 2 * fb);
		return;
	}
	if (f->dir == SplitStacked) {
		s = h * f->ratio / 1000;
		arrangeframe(f->child[0], x, y, w, s);
		arrangeframe(f->child[1], x, y + s, w, h - s);
	} else {
		s = w * f->ratio / 1000;
		arrangeframe(f->child[0], x, y, s, h);
		arrangeframe(f->child[1], x + s, y, w - s, h);
	}
}

/* Lay out all frames, place their clients and move hidden clients away. */
void
arrange(void)
{
	int i;

	if (!rootframe)
		return;
	arrangeframe(rootframe, 0, bh, ww, MAX(wh - bh, 1));
	for (i = 0; i < nclients; i++) {
		if (!clients[i]->frame)
			placeclient(clients[i], HIDEX, bh,
			            clients[i]->gw > 0 ? clients[i]->gw : ww,
			            clients[i]->gh > 0 ? clients[i]->gh : wh - bh);
	}
	drawborders();
}

void
placeclient(Client *c, int x, int y, int w, int h)
{
	XWindowChanges wc;
	XConfigureEvent ce;

	w = MAX(w, 1);
	h = MAX(h, 1);
	if (c->gx == x && c->gy == y && c->gw == w && c->gh == h)
		return;
	c->gx = x;
	c->gy = y;
	c->gw = w;
	c->gh = h;

	wc.x = x;
	wc.y = y;
	wc.width = w;
	wc.height = h;
	XConfigureWindow(dpy, c->win, CWX | CWY | CWWidth | CWHeight, &wc);

	ce.type = ConfigureNotify;
	ce.display = dpy;
	ce.event = c->win;
	ce.window = c->win;
	ce.x = x;
	ce.y = y;
	ce.width = w;
	ce.height = h;
	ce.above = None;
	ce.override_redirect = False;
	ce.border_width = 0;
	XSendEvent(dpy, c->win, False, StructureNotifyMask, (XEvent *)&ce);
}

/* Frame borders are drawn on win in the gap around each client. */
void
drawborders(void)
{
	Frame *v[MAXFRAMES];
	int i, n, fb = framebw();

	if (!rootframe || fb <= 0)
		return;
	n = collectleaves(rootframe, v, 0);
	for (i = 0; i < n; i++) {
		Frame *f = v[i];

		XSetForeground(dpy, dc.gc, f == curframe ? framesel : framenorm);
		XFillRectangle(dpy, win, dc.gc, f->x, f->y, f->w, fb);
		XFillRectangle(dpy, win, dc.gc, f->x, f->y + f->h - fb, f->w, fb);
		XFillRectangle(dpy, win, dc.gc, f->x, f->y, fb, f->h);
		XFillRectangle(dpy, win, dc.gc, f->x + f->w - fb, f->y, fb, f->h);
	}
}

/* Split the current frame; the new (empty) frame becomes current. */
void
splitframe(int dir)
{
	Frame *f = curframe, *a, *b;
	Client *c = f->client;
	Frame *v[MAXFRAMES];
	int size;

	size = dir == SplitStacked ? f->h : f->w;
	if (collectleaves(rootframe, v, 0) >= MAXFRAMES || size / 2 < MINFRAME) {
		showmsg("frame too small to split");
		return;
	}
	pushundo();
	a = newframe(f);
	b = newframe(f);
	f->child[0] = a;
	f->child[1] = b;
	f->dir = dir;
	f->ratio = 500;
	f->client = NULL;
	if (c)
		setframeclient(a, c);
	lastframe = a;
	curframe = b;
	arrange();
	refocus();
}

/* Remove the current frame; its window is hidden, the sibling takes its space. */
void
removeframe(void)
{
	Frame *f = curframe, *p, *s;

	if (!f->parent) {
		showmsg("cannot remove the only frame");
		return;
	}
	pushundo();
	p = f->parent;
	s = p->child[0] == f ? p->child[1] : p->child[0];

	setframeclient(f, NULL);
	if (lastframe == f)
		lastframe = NULL;
	free(f);

	if (s->child[0]) {
		p->dir = s->dir;
		p->ratio = s->ratio;
		p->child[0] = s->child[0];
		p->child[1] = s->child[1];
		p->child[0]->parent = p;
		p->child[1]->parent = p;
	} else {
		p->child[0] = p->child[1] = NULL;
		if (s->client)
			setframeclient(p, s->client);
		if (lastframe == s)
			lastframe = p;
	}
	free(s);

	curframe = p;
	while (curframe->child[0])
		curframe = curframe->child[0];
	if (lastframe == curframe)
		lastframe = NULL;
	arrange();
	refocus();
}

/* Keep only the current frame; all other frames are removed. */
void
onlyframe(void)
{
	if (curframe == rootframe)
		return;
	pushundo();
	freeframes(rootframe, curframe);
	rootframe = curframe;
	rootframe->parent = NULL;
	lastframe = NULL;
	arrange();
	refocus();
}

/* Blank the current frame (show no window in it). */
void
blankframe(void)
{
	if (!curframe->client)
		return;
	setframeclient(curframe, NULL);
	arrange();
	refocus();
}

void
focusnextframe(int d)
{
	Frame *v[MAXFRAMES];
	int i, n;

	n = collectleaves(rootframe, v, 0);
	for (i = 0; i < n && v[i] != curframe; i++)
		;
	if (i < n && n > 1)
		focusframe(v[(i + d + n) % n]);
}

void
focuslastframe(void)
{
	if (lastframe)
		focusframe(lastframe);
}

/* Neighbor frame in a direction, based on frame rects (NULL if none). */
Frame *
neighbor(int dir)
{
	Frame *v[MAXFRAMES], *f = curframe, *best = NULL, *g;
	int i, n, d, bestd = 0, cx, cy;

	n = collectleaves(rootframe, v, 0);
	cx = f->x + f->w / 2;
	cy = f->y + f->h / 2;
	for (i = 0; i < n; i++) {
		g = v[i];
		d = -1;
		switch (dir) {
		case DirLeft:
			if (g->x + g->w <= f->x && cy >= g->y && cy < g->y + g->h)
				d = f->x - (g->x + g->w);
			break;
		case DirRight:
			if (g->x >= f->x + f->w && cy >= g->y && cy < g->y + g->h)
				d = g->x - (f->x + f->w);
			break;
		case DirUp:
			if (g->y + g->h <= f->y && cx >= g->x && cx < g->x + g->w)
				d = f->y - (g->y + g->h);
			break;
		case DirDown:
			if (g->y >= f->y + f->h && cx >= g->x && cx < g->x + g->w)
				d = g->y - (f->y + f->h);
			break;
		}
		if (d >= 0 && (!best || d < bestd)) {
			best = g;
			bestd = d;
		}
	}
	return best;
}

void
focusdir(int dir)
{
	focusframe(neighbor(dir));
}

/* Exchange the contents of two frames (windows move with their frames). */
void
swapframes(Frame *a, Frame *b)
{
	Client *ca = a->client, *cb = b->client;

	a->client = cb;
	b->client = ca;
	if (cb)
		cb->frame = a;
	if (ca)
		ca->frame = b;
}

/* exchange<dir>: move the current window to the neighbor frame; focus follows. */
void
exchangedir(int dir)
{
	Frame *n = neighbor(dir);

	if (!n)
		return;
	pushundo();
	swapframes(curframe, n);
	lastframe = curframe;
	curframe = n;
	arrange();
	refocus();
}

/* swap: exchange the contents of the current and the last focused frame. */
void
swapframe(void)
{
	if (!lastframe || lastframe == curframe)
		return;
	pushundo();
	swapframes(curframe, lastframe);
	arrange();
	refocus();
}

/* ---- undo / redo of frame layouts ---- */

int
snapcount(Frame *f)
{
	if (!f)
		return 0;
	return 1 + snapcount(f->child[0]) + snapcount(f->child[1]);
}

void
snapfill(Frame *f, Snap *s, int *i, int *leafno)
{
	SnapNode *nd = &s->nodes[(*i)++];

	if (!f->child[0]) {
		nd->leaf = 1;
		nd->dir = 0;
		nd->ratio = 0;
		nd->win = f->client ? f->client->win : None;
		if (f == curframe)
			s->cur = *leafno;
		(*leafno)++;
		return;
	}
	nd->leaf = 0;
	nd->dir = f->dir;
	nd->ratio = f->ratio;
	nd->win = None;
	snapfill(f->child[0], s, i, leafno);
	snapfill(f->child[1], s, i, leafno);
}

void
snapshot(Snap *s)
{
	int i = 0, leafno = 0;

	s->n = snapcount(rootframe);
	s->nodes = ecalloc(s->n, sizeof *s->nodes);
	s->cur = 0;
	snapfill(rootframe, s, &i, &leafno);
}

Frame *
buildframe(Frame *parent, const Snap *s, int *i)
{
	const SnapNode *nd = &s->nodes[(*i)++];
	Frame *f = newframe(parent);
	int c;

	if (nd->leaf) {
		if (nd->win && (c = getclient(nd->win)) > -1 &&
		    !clients[c]->frame)
			setframeclient(f, clients[c]);
	} else {
		f->dir = nd->dir;
		f->ratio = nd->ratio;
		f->child[0] = buildframe(f, s, i);
		f->child[1] = buildframe(f, s, i);
	}
	return f;
}

void
restore(const Snap *s)
{
	Frame *v[MAXFRAMES];
	int i = 0, n;

	freeframes(rootframe, NULL);
	rootframe = buildframe(NULL, s, &i);
	lastframe = NULL;
	n = collectleaves(rootframe, v, 0);
	curframe = v[s->cur < n ? s->cur : 0];
	arrange();
	refocus();
}

void
stackpush(Snap *st, int *n, const Snap *s)
{
	if (*n == MAXUNDO) {
		free(st[0].nodes);
		memmove(&st[0], &st[1], sizeof(Snap) * (MAXUNDO - 1));
		(*n)--;
	}
	st[(*n)++] = *s;
}

void
stackclear(Snap *st, int *n)
{
	while (*n > 0)
		free(st[--(*n)].nodes);
}

/* Record the layout before a change; any change invalidates redo. */
void
pushundo(void)
{
	Snap s;

	snapshot(&s);
	stackpush(undostack, &nundo, &s);
	stackclear(redostack, &nredo);
}

void
undo(void)
{
	Snap cur;

	if (nundo == 0) {
		showmsg("nothing to undo");
		return;
	}
	snapshot(&cur);
	stackpush(redostack, &nredo, &cur);
	restore(&undostack[--nundo]);
	free(undostack[nundo].nodes);
}

void
redo(void)
{
	Snap cur;

	if (nredo == 0) {
		showmsg("nothing to redo");
		return;
	}
	snapshot(&cur);
	stackpush(undostack, &nundo, &cur);
	restore(&redostack[--nredo]);
	free(redostack[nredo].nodes);
}

/* ---- frame number overlays (fselect, curframe) ---- */

void
drawnum(int i)
{
	XftDraw *d = XftDrawCreate(dpy, fnumwin[i], DefaultVisual(dpy, screen),
	                           DefaultColormap(dpy, screen));

	XftDrawStringUtf8(d, &dc.sel[ColFG], dc.font.xfont, barpadding_x,
	                  barpadding_y + dc.font.ascent, (XftChar8 *)fnumlbl[i],
	                  strlen(fnumlbl[i]));
	XftDrawDestroy(d);
}

Bool
fnumexpose(Window w)
{
	int i;

	for (i = 0; i < MAXFRAMES; i++) {
		if (fnumwin[i] && fnumwin[i] == w) {
			drawnum(i);
			return True;
		}
	}
	return False;
}

void
hidefnums(void)
{
	int i;

	for (i = 0; i < MAXFRAMES; i++)
		if (fnumwin[i])
			XUnmapWindow(dpy, fnumwin[i]);
	fnummode = 0;
}

/* Label frames with their index: m = 1 all frames, m = 2 current frame only. */
void
showframenums(int m)
{
	Frame *v[MAXFRAMES];
	int i, n, w, h, rx, ry;
	Window child;

	hidefnums();
	n = collectleaves(rootframe, v, 0);
	for (i = 0; i < n; i++) {
		if (m == 2 && v[i] != curframe)
			continue;
		snprintf(fnumlbl[i], sizeof(fnumlbl[i]), "%d", i);
		w = textnw(fnumlbl[i], strlen(fnumlbl[i])) + 2 * barpadding_x;
		h = dc.font.height + 2 * barpadding_y;
		if (!fnumwin[i]) {
			XSetWindowAttributes pa;

			fnumwin[i] = XCreateSimpleWindow(dpy, root, 0, 0, 1, 1, 0,
			                                 dc.sel[ColBG].pixel,
			                                 dc.sel[ColBG].pixel);
			pa.override_redirect = True;
			XChangeWindowAttributes(dpy, fnumwin[i], CWOverrideRedirect, &pa);
			XSelectInput(dpy, fnumwin[i], ExposureMask);
		}
		XTranslateCoordinates(dpy, win, root,
		                      v[i]->x + (v[i]->w - w) / 2,
		                      v[i]->y + (v[i]->h - h) / 2,
		                      &rx, &ry, &child);
		XMoveResizeWindow(dpy, fnumwin[i], rx, ry, w, h);
		XMapRaised(dpy, fnumwin[i]);
		drawnum(i);
	}
	fnummode = m;
	XSync(dpy, False);
}

/* ---- modal input: fselect and resize ---- */

const char *
modelabel(void)
{
	if (mode == ModeResize)
		return "resize: C-n/C-p/C-f/C-b or arrows, Return to finish";
	return "frame: 0-9 to select, Escape to cancel";
}

void
startmode(int m)
{
	mode = m;
	modepushed = False;
	if (m == ModeFselect)
		showframenums(1);
	XGrabKeyboard(dpy, win, False, GrabModeAsync, GrabModeAsync, CurrentTime);
	drawbar();
}

void
endmode(void)
{
	mode = ModeNone;
	hidefnums();
	XUngrabKeyboard(dpy, CurrentTime);
	drawbar();
}

void
modekeypress(KeySym keysym, unsigned int state)
{
	Frame *v[MAXFRAMES];
	Bool ctrl = (state & ControlMask) != 0;
	int n, d;

	if (mode == ModeFselect) {
		endmode();
		if (keysym >= XK_0 && keysym <= XK_9) {
			d = keysym - XK_0;
			n = collectleaves(rootframe, v, 0);
			if (d < n)
				focusframe(v[d]);
		}
		return;
	}

	/* ModeResize */
	if (keysym == XK_Return || keysym == XK_KP_Enter ||
	    keysym == XK_Escape || (ctrl && keysym == XK_g)) {
		endmode();
	} else if (keysym == XK_Down || (ctrl && keysym == XK_n)) {
		resizeframe(DirDown);
	} else if (keysym == XK_Up || (ctrl && keysym == XK_p)) {
		resizeframe(DirUp);
	} else if (keysym == XK_Right || (ctrl && keysym == XK_f)) {
		resizeframe(DirRight);
	} else if (keysym == XK_Left || (ctrl && keysym == XK_b)) {
		resizeframe(DirLeft);
	}
}

/*
 * Move the edge of the current frame in direction dir: find the nearest
 * split whose boundary is that edge and shift its ratio, keeping both
 * sides at least MINFRAME.
 */
void
resizeframe(int dir)
{
	Frame *child = curframe, *n;
	int want = (dir == DirUp || dir == DirDown) ? SplitStacked : SplitSide;
	Bool grow = (dir == DirDown || dir == DirRight);
	int total, r, first;

	for (n = curframe->parent; n; child = n, n = n->parent) {
		if (n->dir != want || (n->child[0] == child) != grow)
			continue;
		total = want == SplitStacked ? n->h : n->w;
		r = n->ratio + (grow ? RESIZESTEP : -RESIZESTEP);
		first = total * r / 1000;
		if (first < MINFRAME || total - first < MINFRAME)
			return;
		if (!modepushed) {
			pushundo();
			modepushed = True;
		}
		n->ratio = r;
		arrange();
		return;
	}
}


void
fullscreen(const Arg *arg)
{
	XEvent e;

	e.type = ClientMessage;
	e.xclient.window = win;
	e.xclient.message_type = wmatom[WMState];
	e.xclient.format = 32;
	e.xclient.data.l[0] = 2;
	e.xclient.data.l[1] = wmatom[WMFullscreen];
	e.xclient.data.l[2] = 0;
	XSendEvent(dpy, root, False, SubstructureNotifyMask, &e);
}

int
getclient(Window w)
{
	int i;

	for (i = 0; i < nclients; i++) {
		if (clients[i]->win == w)
			return i;
	}

	return -1;
}

XftColor
getcolor(const char *colstr)
{
	XftColor color;

	if (!XftColorAllocName(dpy, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen), colstr, &color))
		die("%s: cannot allocate color '%s'\n", argv0, colstr);

	return color;
}

Bool
gettextprop(Window w, Atom atom, char *text, unsigned int size)
{
	char **list = NULL;
	int n;
	XTextProperty name;

	if (!text || size == 0)
		return False;

	text[0] = '\0';
	XGetTextProperty(dpy, w, &name, atom);
	if (!name.nitems)
		return False;

	if (name.encoding == XA_STRING) {
		strncpy(text, (char *)name.value, size - 1);
	} else if (XmbTextPropertyToTextList(dpy, &name, &list, &n) >= Success
	           && n > 0 && *list) {
		strncpy(text, *list, size - 1);
		XFreeStringList(list);
	}
	text[size - 1] = '\0';
	XFree(name.value);

	return True;
}

void
initfont(const char *fontstr)
{
	if (!(dc.font.xfont = XftFontOpenName(dpy, screen, fontstr))
	    && !(dc.font.xfont = XftFontOpenName(dpy, screen, "fixed")))
		die("error, cannot load font: '%s'\n", fontstr);

	dc.font.ascent = dc.font.xfont->ascent;
	dc.font.descent = dc.font.xfont->descent;
	dc.font.height = dc.font.ascent + dc.font.descent;
}

Bool
isprotodel(Client *cl)
{
	int i, n;
	Atom *protocols;
	Bool ret = False;

	if (XGetWMProtocols(dpy, cl->win, &protocols, &n)) {
		for (i = 0; !ret && i < n; i++) {
			if (protocols[i] == wmatom[WMDelete])
				ret = True;
		}
		XFree(protocols);
	}

	return ret;
}

void
addhistory(const char *s)
{
	if (nhistory > 0 && !strcmp(history[nhistory - 1], s)) {
		histpos = nhistory;
		return;
	}
	if (nhistory == INPUT_MAX_HISTORY) {
		free(history[0]);
		memmove(&history[0], &history[1],
		        sizeof(char *) * (INPUT_MAX_HISTORY - 1));
		nhistory--;
	}
	history[nhistory++] = strdup(s);
	histpos = nhistory;
}

void
showversion(const Arg *arg)
{
	snprintf(msgbuf, sizeof(msgbuf), "tabbed-"VERSION);
	hasmsg = True;
	msgstart();
	drawbar();
}

void
windows(const Arg *arg)
{
	showlist = !showlist;
	hasmsg = False;
	drawbar();
}

void
redisplay(const Arg *arg)
{
	hidepopup();
	showlist = False;
	hasmsg = False;
	drawbar();
}

void
lastmsg(const Arg *arg)
{
	if (msgbuf[0] == '\0')
		return;
	hasmsg = True;
	msgstart();
	drawbar();
}

void
showinfo(const Arg *arg)
{
	int i = curidx();

	if (i < 0)
		snprintf(msgbuf, sizeof(msgbuf), "no window");
	else
		snprintf(msgbuf, sizeof(msgbuf), "%d/%d %s", i,
		         nclients, clients[i]->name);
	hasmsg = True;
	msgstart();
	drawbar();
}


/* ---- popup overlay window (multi-line, bordered) ---- */

static const char *commandnames[] = {
	"abort", "banish", "colon", "chdir", "commands", "curframe", "delete", "echo",
	"escape", "exchangedown", "exchangeleft", "exchangeright", "exchangeup",
	"exec", "focus", "focusdown", "focusleft", "focuslast", "focusprev",
	"focusright", "focusup", "fselect", "fullscreen", "help", "hsplit",
	"info", "kill", "lastmsg", "meta", "next", "only", "other", "prev",
	"quit", "redisplay", "redo", "remove", "resize", "run", "select",
	"swap", "title", "undo", "version", "vsplit", "windows",
};

static void
drawpopup(void)
{
	char tmp[sizeof(popbuf)], *line, *next;
	XftDraw *d;
	int y;

	if (!showpop)
		return;
	XClearWindow(dpy, popwin);
	snprintf(tmp, sizeof(tmp), "%s", popbuf);
	d = XftDrawCreate(dpy, popwin, DefaultVisual(dpy, screen),
	                  DefaultColormap(dpy, screen));
	y = barpadding_y + dc.font.ascent;
	for (line = tmp; line; line = next) {
		next = strchr(line, '\n');
		if (next)
			*next++ = '\0';
		XftDrawStringUtf8(d, &dc.norm[ColFG], dc.font.xfont,
		                  barpadding_x, y, (XftChar8 *)line,
		                  strlen(line));
		y += dc.font.height;
	}
	XftDrawDestroy(d);
}

static void
showpopup(const char *text)
{
	const char *p, *q;
	int x, y, w = 0, h, nl = 1, len;
	Window child;

	snprintf(popbuf, sizeof(popbuf), "%s", text);
	for (p = popbuf; ; p = q + 1) {
		q = strchr(p, '\n');
		len = q ? (int)(q - p) : (int)strlen(p);
		w = MAX(w, textnw(p, len));
		if (!q)
			break;
		nl++;
	}
	w += 2 * barpadding_x;
	h = nl * dc.font.height + 2 * barpadding_y;
	XTranslateCoordinates(dpy, win, root, 0, 0, &x, &y, &child);
	XMoveResizeWindow(dpy, popwin, x, y + bh, w, h);
	XMapRaised(dpy, popwin);
	showpop = True;
	msgstart();
	drawpopup();
	XSync(dpy, False);
}

static void
hidepopup(void)
{
	if (showpop) {
		XUnmapWindow(dpy, popwin);
		showpop = False;
	}
}

/* Lay out items in columns (column-major) inside the popup. */
static void
showcolumns(const char *title, const char **items, int n)
{
	char text[4096], line[1024];
	int i, r, c, idx, w = 0, cols = 3, rows;

	if (n <= 0)
		return;
	if (n < cols)
		cols = n;
	rows = (n + cols - 1) / cols;
	for (i = 0; i < n; i++)
		w = MAX(w, (int)strlen(items[i]));

	snprintf(text, sizeof(text), "%s", title);
	for (r = 0; r < rows; r++) {
		line[0] = '\0';
		for (c = 0; c < cols; c++) {
			idx = c * rows + r;
			if (idx >= n)
				break;
			if (c == cols - 1 || idx + rows >= n)
				snprintf(line + strlen(line), sizeof(line) - strlen(line),
				         "%s", items[idx]);
			else
				snprintf(line + strlen(line), sizeof(line) - strlen(line),
				         "%-*s  ", w, items[idx]);
		}
		if (strlen(text) + strlen(line) + 2 < sizeof(text))
			snprintf(text + strlen(text), sizeof(text) - strlen(text),
			         "\n%s", line);
	}
	showpopup(text);
}

void
showmsg(const char *msg)
{
	if (strchr(msg, '\n')) {
		showpopup(msg);
		return;
	}
	snprintf(msgbuf, sizeof(msgbuf), "%s", msg);
	hasmsg = True;
	msgstart();
	drawbar();
}

void
showcommands(void)
{
	const char *title = "commands:";

	showcolumns(title, commandnames, LENGTH(commandnames));
}

void
showhelp(const Arg *arg)
{
	static char items[LENGTH(prefix_keys)][64];
	const char *ptrs[LENGTH(prefix_keys)];
	unsigned int i;
	const char *key;

	for (i = 0; i < LENGTH(prefix_keys); i++) {
		key = XKeysymToString(prefix_keys[i].keysym);
		if (!key)
			key = "?";
		snprintf(items[i], sizeof(items[i]), "%s%s%s %s",
		         prefix_keys[i].mod & ControlMask ? "C-" : "",
		         prefix_keys[i].mod & Mod1Mask ? "M-" : "",
		         key, prefix_keys[i].cmd);
		ptrs[i] = items[i];
	}
	showcolumns("after prefix C-a:", ptrs, LENGTH(prefix_keys));
}

void
startinput(const char *prefill, Bool shell)
{
	inputmode = True;
	inputshell = shell;
	snprintf(inputbuf, sizeof(inputbuf), "%s", prefill ? prefill : "");
	inputcursor = strlen(inputbuf);
	histpos = nhistory;
	XGrabKeyboard(dpy, win, False, GrabModeAsync, GrabModeAsync,
	              CurrentTime);
	drawbar();
}

void
endinput(void)
{
	inputmode = False;
	inputshell = False;
	XUngrabKeyboard(dpy, CurrentTime);
	drawbar();
}

int
getcompletions(const char *action, const char *word, char *lcp, size_t size)
{
	int pfd[2], n = 0;
	char line[BUFSIZ], *p;
	FILE *f;
	pid_t pid;

	lcp[0] = '\0';
	if (pipe(pfd) == -1)
		return 0;
	if ((pid = fork()) == -1) {
		close(pfd[0]);
		close(pfd[1]);
		return 0;
	}
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], STDOUT_FILENO);
		close(pfd[1]);
		execlp("bash", "bash", "-c", "compgen -A \"$1\" -- \"$2\"",
		       "bash", action, word, (char *)NULL);
		_exit(127);
	}
	close(pfd[1]);
	if (!(f = fdopen(pfd[0], "r"))) {
		close(pfd[0]);
		return 0;
	}
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = '\0';
		if (n == 0) {
			snprintf(lcp, size, "%s", line);
		} else {
			for (p = lcp; *p && *p == line[p - lcp]; p++)
				;
			*p = '\0';
		}
		n++;
	}
	fclose(f);

	return n;
}

/* completion candidates for the current word */
static char candbuf[64][256];
static int ncand;

static void
addcand(const char *c, const char *partial)
{
	if (ncand >= (int)LENGTH(candbuf))
		return;
	if (strncmp(c, partial, strlen(partial)) != 0)
		return;
	snprintf(candbuf[ncand++], sizeof(candbuf[0]), "%s", c);
}

/* Complete word starting at start from candbuf: extend to common prefix,
 * or show all candidates in the popup when there is no progress. */
static void
applycands(char *start)
{
	char lcp[256], *items[LENGTH(candbuf)];
	size_t room = sizeof(inputbuf) - (size_t)(start - inputbuf);
	int i, j;

	if (ncand == 0)
		return;
	snprintf(lcp, sizeof(lcp), "%s", candbuf[0]);
	for (i = 1; i < ncand; i++) {
		for (j = 0; lcp[j] && candbuf[i][j] && lcp[j] == candbuf[i][j]; j++)
			;
		lcp[j] = '\0';
	}
	if (ncand == 1) {
		snprintf(start, room, "%s", lcp);
	} else if (strlen(lcp) > strlen(start)) {
		snprintf(start, room, "%s", lcp);
	} else {
		for (i = 0; i < ncand; i++)
			items[i] = candbuf[i];
		showcolumns("completions:", (const char **)items, ncand);
	}
}

void
inputcomplete(void)
{
	char lcp[BUFSIZ], first[64], num[16], *word, *sp;
	const char *action;
	int i, n;

	ncand = 0;

	if (inputshell) {
		sp = strrchr(inputbuf, ' ');
		word = sp ? sp + 1 : inputbuf;
		action = sp ? "file" : "command";
		n = getcompletions(action, word, lcp, sizeof(lcp));
		if (n == 0)
			return;
		snprintf(word, sizeof(inputbuf) - (word - inputbuf),  "%s",
		         lcp);
		return;
	}

	sp = strchr(inputbuf, ' ');
	if (!sp) {
		/* first word: command names */
		for (i = 0; i < (int)LENGTH(commandnames); i++)
			addcand(commandnames[i], inputbuf);
		applycands(inputbuf);
		return;
	}

	snprintf(first, sizeof(first), "%.*s", (int)(sp - inputbuf), inputbuf);
	word = strrchr(inputbuf, ' ') + 1;

	if (!strcmp(first, "select") && sp == strrchr(inputbuf, ' ')) {
		/* window numbers and names */
		for (i = 0; i < nclients; i++) {
			snprintf(num, sizeof(num), "%d", i);
			addcand(num, word);
			addcand(clients[i]->name, word);
		}
		applycands(word);
	} else if (!strcmp(first, "chdir")) {
		/* directory names */
		n = getcompletions("directory", word, lcp, sizeof(lcp));
		if (n == 0)
			return;
		snprintf(word, sizeof(inputbuf) - (word - inputbuf),  "%s",
		         lcp);
	} else if (!strcmp(first, "exec") || !strcmp(first, "verbexec")) {
		/* shell command or file names */
		action = (word == inputbuf + strlen(first) + 1) ? "command" : "file";
		n = getcompletions(action, word, lcp, sizeof(lcp));
		if (n == 0)
			return;
		snprintf(word, sizeof(inputbuf) - (word - inputbuf),  "%s",
		         lcp);
	}
}

void
execinput(const char *line, Bool shell)
{
	const char *p = line;

	while (*p == ' ')
		p++;
	if (shell) {
		if (*p)
			shellspawn(p);
		return;
	}
	if (*p)
		exec_command(p);
}

void
inputkeypress(const XEvent *e, KeySym keysym)
{
	XKeyEvent key = e->xkey;
	Bool ctrl = (key.state & ControlMask) != 0;
	Bool meta = (key.state & Mod1Mask) != 0;
	char buf[64];
	int len, n;

	n = strlen(inputbuf);

	if (keysym == XK_Escape || (ctrl && keysym == XK_g)) {
		endinput();
		return;
	}
	if (keysym == XK_Return || keysym == XK_KP_Enter || (ctrl && keysym == XK_m)) {
		char line[BUFSIZ];
		Bool shell = inputshell;

		snprintf(line, sizeof(line), "%s", inputbuf);
		if (line[0])
			addhistory(line);
		endinput();
		execinput(line, shell);
		return;
	}
	if (keysym == XK_Tab) {
		inputcomplete();
		inputcursor = strlen(inputbuf);
		drawbar();
		return;
	}

	/* movement */
	if ((ctrl && keysym == XK_a) || keysym == XK_Home) {
		inputcursor = 0;
	} else if ((ctrl && keysym == XK_e) || keysym == XK_End) {
		inputcursor = n;
	} else if ((ctrl && keysym == XK_b) || keysym == XK_Left) {
		if (inputcursor > 0)
			inputcursor--;
	} else if ((ctrl && keysym == XK_f) || keysym == XK_Right) {
		if (inputcursor < n)
			inputcursor++;
	} else if (meta && keysym == XK_b) {
		while (inputcursor > 0 && inputbuf[inputcursor - 1] == ' ')
			inputcursor--;
		while (inputcursor > 0 && inputbuf[inputcursor - 1] != ' ')
			inputcursor--;
	} else if (meta && keysym == XK_f) {
		while (inputcursor < n && inputbuf[inputcursor] == ' ')
			inputcursor++;
		while (inputcursor < n && inputbuf[inputcursor] != ' ')
			inputcursor++;

	/* deletion */
	} else if ((ctrl && keysym == XK_d) || keysym == XK_Delete) {
		if (inputcursor < n)
			memmove(inputbuf + inputcursor, inputbuf + inputcursor + 1,
			        n - inputcursor);
	} else if (keysym == XK_BackSpace || (ctrl && keysym == XK_h)) {
		if (inputcursor > 0) {
			memmove(inputbuf + inputcursor - 1, inputbuf + inputcursor,
			        n - inputcursor + 1);
			inputcursor--;
		}
	} else if (ctrl && keysym == XK_k) {
		inputbuf[inputcursor] = '\0';
	} else if (ctrl && keysym == XK_u) {
		memmove(inputbuf, inputbuf + inputcursor, n - inputcursor + 1);
		inputcursor = 0;
	} else if ((ctrl && keysym == XK_w) ||
	           (meta && keysym == XK_BackSpace)) {
		int i = inputcursor;

		while (i > 0 && inputbuf[i - 1] == ' ')
			i--;
		while (i > 0 && inputbuf[i - 1] != ' ')
			i--;
		memmove(inputbuf + i, inputbuf + inputcursor, n - inputcursor + 1);
		inputcursor = i;

	/* history */
	} else if ((ctrl && keysym == XK_p) || keysym == XK_Up) {
		if (histpos > 0)
			snprintf(inputbuf, sizeof(inputbuf), "%s",
			         history[--histpos]);
		else
			goto redraw;
		inputcursor = strlen(inputbuf);
	} else if ((ctrl && keysym == XK_n) || keysym == XK_Down) {
		if (histpos < nhistory - 1)
			snprintf(inputbuf, sizeof(inputbuf), "%s",
			         history[++histpos]);
		else if (histpos < nhistory) {
			histpos = nhistory;
			inputbuf[0] = '\0';
		} else
			goto redraw;
		inputcursor = strlen(inputbuf);

	/* insertion */
	} else if (!ctrl && !meta) {
		len = XLookupString(&key, buf, sizeof(buf) - 1, NULL, NULL);
		if (len <= 0 || (unsigned char)buf[0] < ' ')
			return;
		buf[len] = '\0';
		if (n + len < (int)sizeof(inputbuf)) {
			memmove(inputbuf + inputcursor + len,
			        inputbuf + inputcursor, n - inputcursor + 1);
			memcpy(inputbuf + inputcursor, buf, len);
			inputcursor += len;
		}
	}

redraw:
	drawbar();
}

Bool
ismodifierkey(KeySym keysym)
{
	return (keysym >= XK_Shift_L && keysym <= XK_Hyper_R) ||
	       keysym == XK_Caps_Lock || keysym == XK_Shift_Lock ||
	       keysym == XK_Num_Lock || keysym == XK_Scroll_Lock ||
	       keysym == XK_ISO_Level3_Shift || keysym == XK_Mode_switch;
}

void
keypress(const XEvent *e)
{
	const XKeyEvent *ev = &e->xkey;
	unsigned int i, state;
	KeySym keysym0 = XkbKeycodeToKeysym(dpy, (KeyCode)ev->keycode, 0, 0);
	KeySym keysym1 = XkbKeycodeToKeysym(dpy, (KeyCode)ev->keycode, 0, 1);
	KeySym keysym = (ShiftMask & ev->state) ? keysym1 : keysym0;

	/* only modifiers that matter for bindings; Shift is folded into keysym */
	state = CLEANMASK(ev->state) & (ControlMask | Mod1Mask | Mod3Mask | Mod4Mask);

	hidepopup();
	if (hasmsg) {
		hasmsg = False;
		showlist = False;
		drawbar();
	}
	if (fnummode == 2)
		hidefnums();
	if (inputmode) {
		inputkeypress(e, keysym);
		return;
	}
	if (mode != ModeNone) {
		modekeypress(keysym, state);
		return;
	}
	if (prefixpending) {
		/* lone modifier presses must not cancel the prefix */
		if (ismodifierkey(keysym))
			return;
		prefixpending = False;
		XUngrabKeyboard(dpy, CurrentTime);
		for (i = 0; i < LENGTH(prefix_keys); i++) {
			if (keysym == prefix_keys[i].keysym &&
			    state == prefix_keys[i].mod) {
				exec_command(prefix_keys[i].cmd);
				break;
			}
		}
		return;
	}
	if (keysym == prefix_key && state == prefix_mod) {
		prefixpending = True;
		XGrabKeyboard(dpy, win, False, GrabModeAsync,
		              GrabModeAsync, CurrentTime);
	}
}

/* chdir <directory>: change tabbed's working directory so that subsequently
 * spawned programs (terminals, shell commands) inherit it. */
void
changedir(const char *path)
{
	char buf[BUFSIZ];

	if (!path || !*path) {
		showmsg("usage: chdir <directory>");
		return;
	}
	if (chdir(path) == -1) {
		snprintf(buf, sizeof(buf), "chdir: %s: %s", path,
		         strerror(errno));
		showmsg(buf);
		return;
	}
	if (!getcwd(buf, sizeof(buf)))
		buf[0] = '\0';
	showmsg(buf);
}

void
exec_command(const char *cmd)
{
	char buf[BUFSIZ], *name, *arg;
	Arg a;

	snprintf(buf, sizeof(buf), "%s", cmd);
	name = buf;
	while (*name == ' ')
		name++;
	arg = name;
	while (*arg && *arg != ' ')
		arg++;
	if (*arg) {
		*arg++ = '\0';
		while (*arg == ' ')
			arg++;
	}

	if (!strcmp(name, "other")) {
		a.i = 0;
		rotate(&a);
	} else if (!strcmp(name, "next")) {
		a.i = +1;
		rotate(&a);
	} else if (!strcmp(name, "prev")) {
		a.i = -1;
		rotate(&a);
	} else if (!strcmp(name, "select")) {
		if (!*arg) {
			startinput("select ", False);
		} else if (!strcmp(arg, "-")) {
			blankframe();
		} else {
			selectnamed(arg);
		}
	} else if (!strcmp(name, "vsplit")) {
		splitframe(SplitStacked);
	} else if (!strcmp(name, "hsplit")) {
		splitframe(SplitSide);
	} else if (!strcmp(name, "remove")) {
		removeframe();
	} else if (!strcmp(name, "only")) {
		onlyframe();
	} else if (!strcmp(name, "focus")) {
		focusnextframe(+1);
	} else if (!strcmp(name, "focusprev")) {
		focusnextframe(-1);
	} else if (!strcmp(name, "focuslast")) {
		focuslastframe();
	} else if (!strcmp(name, "focusleft")) {
		focusdir(DirLeft);
	} else if (!strcmp(name, "focusright")) {
		focusdir(DirRight);
	} else if (!strcmp(name, "focusup")) {
		focusdir(DirUp);
	} else if (!strcmp(name, "focusdown")) {
		focusdir(DirDown);
	} else if (!strcmp(name, "exchangeleft")) {
		exchangedir(DirLeft);
	} else if (!strcmp(name, "exchangeright")) {
		exchangedir(DirRight);
	} else if (!strcmp(name, "exchangeup")) {
		exchangedir(DirUp);
	} else if (!strcmp(name, "exchangedown")) {
		exchangedir(DirDown);
	} else if (!strcmp(name, "swap")) {
		swapframe();
	} else if (!strcmp(name, "fselect")) {
		startmode(ModeFselect);
	} else if (!strcmp(name, "curframe")) {
		showframenums(2);
		msgstart();
	} else if (!strcmp(name, "resize")) {
		startmode(ModeResize);
	} else if (!strcmp(name, "undo")) {
		undo();
	} else if (!strcmp(name, "redo")) {
		redo();
	} else if (!strcmp(name, "delete")) {
		killclient(cursel());
	} else if (!strcmp(name, "kill")) {
		if (cursel())
			XKillClient(dpy, cursel()->win);
	} else if (!strcmp(name, "title")) {
		if (!cursel())
			showmsg("no window");
		else if (!*arg)
			startinput("title ", False);
		else {
			snprintf(cursel()->name, sizeof(cursel()->name),
			         "%.255s", arg);
			xsettitle(win, cursel()->name);
			drawbar();
		}
	} else if (!strcmp(name, "banish")) {
		banish();
	} else if (!strcmp(name, "colon")) {
		startinput(arg, False);
	} else if (!strcmp(name, "run")) {
		/* run a program directly (no terminal wrapper) */
		if (*arg) {
			a.v = (char *[]){ "/bin/sh", "-c", arg, NULL };
			spawn(&a);
		}
	} else if (!strcmp(name, "chdir")) {
		changedir(arg);
	} else if (!strcmp(name, "exec")) {
		if (*arg)
			shellspawn(arg);
		else
			startinput("", True);
	} else if (!strcmp(name, "info")) {
		showinfo(NULL);
	} else if (!strcmp(name, "redisplay")) {
		redisplay(NULL);
	} else if (!strcmp(name, "lastmsg")) {
		lastmsg(NULL);
	} else if (!strcmp(name, "version")) {
		showversion(NULL);
	} else if (!strcmp(name, "windows")) {
		windows(NULL);
	} else if (!strcmp(name, "help")) {
		showhelp(NULL);
	} else if (!strcmp(name, "echo")) {
		showmsg(arg);
	} else if (!strcmp(name, "meta")) {
		sendprefixkey();
	} else if (!strcmp(name, "fullscreen")) {
		fullscreen(NULL);
	} else if (!strcmp(name, "escape")) {
		setprefix(arg);
	} else if (!strcmp(name, "commands")) {
		showcommands();
	} else if (!strcmp(name, "abort")) {
		/* nothing to do: prefix already cancelled */
	} else if (!strcmp(name, "quit")) {
		running = False;
	} else {
		snprintf(msgbuf, sizeof(msgbuf), "unknown command: %.200s", name);
		hasmsg = True;
		msgstart();
		drawbar();
	}
}

void
banish(void)
{
	if (!cursel())
		return;
	XWarpPointer(dpy, None, win, 0, 0, 0, 0, ww - 1, wh - 1);
}

void
shellspawn(const char *line)
{
	static char buf[BUFSIZ];
	Arg arg;

	/* "exec" makes the program replace sh, so it is tabbed's direct child */
	snprintf(buf, sizeof(buf), "exec %s", line);
	arg.v = (char *[]){ "/bin/sh", "-c", buf, NULL };
	spawn(&arg);
}

void
sendprefixkey(void)
{
	XKeyEvent ke;

	if (!cursel())
		return;
	memset(&ke, 0, sizeof(ke));
	ke.display = dpy;
	ke.window = cursel()->win;
	ke.root = root;
	ke.subwindow = None;
	ke.time = CurrentTime;
	ke.same_screen = True;
	ke.keycode = XKeysymToKeycode(dpy, prefix_key);
	ke.state = prefix_mod;
	ke.type = KeyPress;
	XSendEvent(dpy, cursel()->win, False, KeyPressMask, (XEvent *)&ke);
	ke.type = KeyRelease;
	XSendEvent(dpy, cursel()->win, False, KeyReleaseMask, (XEvent *)&ke);
}

/* Parse "[C-][M-]key" into prefix_mod/prefix_key and regrab on all clients. */
void
setprefix(const char *spec)
{
	unsigned int mod = 0;
	KeySym ks;
	int i;
	const char *p = spec;

	if (!spec || !*spec) {
		showmsg("usage: escape [C-][M-]key");
		return;
	}
	if (!strncmp(p, "C-", 2)) {
		mod |= ControlMask;
		p += 2;
	}
	if (!strncmp(p, "M-", 2)) {
		mod |= Mod1Mask;
		p += 2;
	}
	if ((ks = XStringToKeysym(p)) == NoSymbol) {
		showmsg("escape: unknown key");
		return;
	}
	for (i = 0; i < nclients; i++)
		XUngrabKey(dpy, AnyKey, AnyModifier, clients[i]->win);
	prefix_mod = mod;
	prefix_key = ks;
	for (i = 0; i < nclients; i++)
		grabprefix(clients[i]->win);
	showmsg("escape changed");
}

void
grabprefix(Window w)
{
	unsigned int modifiers[] = { 0, LockMask, numlockmask,
	                             numlockmask | LockMask };
	KeyCode code;
	unsigned int j;

	if (!(code = XKeysymToKeycode(dpy, prefix_key)))
		return;
	for (j = 0; j < LENGTH(modifiers); j++)
		XGrabKey(dpy, code, prefix_mod | modifiers[j], w, True,
		         GrabModeAsync, GrabModeAsync);
}

void
killclient(Client *cl)
{
	XEvent ev;

	if (!cl)
		return;

	if (isprotodel(cl) && !cl->closed) {
		ev.type = ClientMessage;
		ev.xclient.window = cl->win;
		ev.xclient.message_type = wmatom[WMProtocols];
		ev.xclient.format = 32;
		ev.xclient.data.l[0] = wmatom[WMDelete];
		ev.xclient.data.l[1] = CurrentTime;
		XSendEvent(dpy, cl->win, False, NoEventMask, &ev);
		cl->closed = True;
	} else {
		XKillClient(dpy, cl->win);
	}
}

void
manage(Window w)
{
	updatenumlockmask();
	{
		int nextpos, cur = curidx();
		Client *c;
		XEvent e;

		XWithdrawWindow(dpy, w, 0);
		XReparentWindow(dpy, w, win, 0, bh);
		XSelectInput(dpy, w, PropertyChangeMask |
		             StructureNotifyMask | EnterWindowMask);
		XSync(dpy, False);

		grabprefix(w);
		XGrabButton(dpy, AnyButton, AnyModifier, w, False, ButtonPressMask,
		            GrabModeSync, GrabModeSync, None, None);

		c = ecalloc(1, sizeof *c);
		c->win = w;

		nclients++;
		clients = erealloc(clients, sizeof(Client *) * nclients);

		if(npisrelative) {
			nextpos = cur + newposition;
		} else {
			if (newposition < 0)
				nextpos = nclients - newposition;
			else
				nextpos = newposition;
		}
		if (nextpos >= nclients)
			nextpos = nclients - 1;
		if (nextpos < 0)
			nextpos = 0;

		if (nclients > 1 && nextpos < nclients - 1)
			memmove(&clients[nextpos + 1], &clients[nextpos],
			        sizeof(Client *) * (nclients - nextpos - 1));

		clients[nextpos] = c;
		updatetitle(nextpos);

		XLowerWindow(dpy, w);
		XMapWindow(dpy, w);

		e.xclient.window = w;
		e.xclient.type = ClientMessage;
		e.xclient.message_type = wmatom[XEmbed];
		e.xclient.format = 32;
		e.xclient.data.l[0] = CurrentTime;
		e.xclient.data.l[1] = XEMBED_EMBEDDED_NOTIFY;
		e.xclient.data.l[2] = 0;
		e.xclient.data.l[3] = win;
		e.xclient.data.l[4] = 0;
		XSendEvent(dpy, root, False, NoEventMask, &e);

		XSync(dpy, False);

		/* a new window is shown in the current frame (sdorfehs) */
		if (nextfocus || !cursel())
			setframeclient(curframe, c);
		nextfocus = foreground;
		arrange();
		refocus();
	}
}

void
maprequest(const XEvent *e)
{
	const XMapRequestEvent *ev = &e->xmaprequest;

	if (getclient(ev->window) < 0)
		manage(ev->window);
}

void
propertynotify(const XEvent *e)
{
	const XPropertyEvent *ev = &e->xproperty;
	XWMHints *wmh;
	int c;

	if (ev->state == PropertyNewValue && ev->atom == XA_WM_HINTS &&
	           (c = getclient(ev->window)) > -1 &&
	           (wmh = XGetWMHints(dpy, clients[c]->win))) {
		if (wmh->flags & XUrgencyHint) {
			XFree(wmh);
			wmh = XGetWMHints(dpy, win);
			if (clients[c] != cursel()) {
				if (urgentswitch && wmh &&
				    !(wmh->flags & XUrgencyHint)) {
					/* only switch, if tabbed was focused
					 * since last urgency hint if WMHints
					 * could not be received,
					 * default to no switch */
					selectclient(clients[c]);
				} else {
					/* if no switch should be performed,
					 * mark tab as urgent */
					clients[c]->urgent = True;
					drawbar();
				}
			}
			if (wmh && !(wmh->flags & XUrgencyHint)) {
				/* update tabbed urgency hint
				 * if not set already */
				wmh->flags |= XUrgencyHint;
				XSetWMHints(dpy, win, wmh);
			}
		}
		XFree(wmh);
	} else if (ev->state != PropertyDelete && ev->atom == XA_WM_NAME &&
	           (c = getclient(ev->window)) > -1) {
		updatetitle(c);
	}
}

void
rotate(const Arg *arg)
{
	int idx, n;

	if (arg->i == 0) {
		/* other: last focused window */
		if (lastclient && getclient(lastclient->win) > -1)
			selectclient(lastclient);
		return;
	}
	if (nclients == 0)
		return;
	idx = curidx();
	if (idx < 0)
		n = arg->i > 0 ? 0 : nclients - 1;
	else
		n = ((idx + arg->i) % nclients + nclients) % nclients;
	selectclient(clients[n]);
}

/* select by index (numeric) or exact window title */
void
selectnamed(const char *arg)
{
	const char *p;
	int i;

	for (p = arg; *p >= '0' && *p <= '9'; p++)
		;
	if (*arg && !*p) {
		i = atoi(arg);
		if (i >= 0 && i < nclients)
			selectclient(clients[i]);
		else
			showmsg("no such window");
		return;
	}
	for (i = 0; i < nclients; i++) {
		if (!strcmp(clients[i]->name, arg)) {
			selectclient(clients[i]);
			return;
		}
	}
	showmsg("no such window");
}

void
addadopt(pid_t pid)
{
	if (nadopt < MAX_ADOPT) {
		adopt[nadopt].pid = pid;
		adopt[nadopt].tries = 0;
		nadopt++;
	}
}

static void
deladopt(int i)
{
	memmove(&adopt[i], &adopt[i + 1], sizeof(Adopt) * (nadopt - i - 1));
	nadopt--;
}

/* Parent pid of a process from /proc, or -1 if unavailable. */
static long
getppid_of(long pid)
{
	char path[64], buf[512], *p;
	long ppid = -1;
	FILE *f;

	snprintf(path, sizeof(path), "/proc/%ld/stat", pid);
	if (!(f = fopen(path, "r")))
		return -1;
	if (fgets(buf, sizeof(buf), f) && (p = strrchr(buf, ')')))
		sscanf(p + 1, " %*c %ld", &ppid);
	fclose(f);
	return ppid;
}

Bool
getwinpid(Window w, long *pid)
{
	Atom type;
	int format;
	unsigned long n, after;
	unsigned char *data = NULL;
	Bool ok = False;

	if (XGetWindowProperty(dpy, w, wmatom[WMPid], 0, 1, False,
	    XA_CARDINAL, &type, &format, &n, &after, &data) == Success) {
		if (data && type == XA_CARDINAL && format == 32 && n == 1) {
			*pid = *(long *)data;
			ok = True;
		}
		if (data)
			XFree(data);
	}
	return ok;
}

/* Reparent mapped top-level windows of our direct children into tabbed. */
void
adoptscan(void)
{
	Window rootret, parentret, *children = NULL;
	XWindowAttributes wa;
	unsigned int i, n;
	long pid;
	int j;

	if (XQueryTree(dpy, root, &rootret, &parentret, &children, &n)) {
		for (i = 0; i < n; i++) {
			if (children[i] == win || children[i] == popwin ||
			    getclient(children[i]) > -1)
				continue;
			if (!getwinpid(children[i], &pid))
				continue;
			for (j = 0; j < nadopt; j++) {
				if (adopt[j].pid == pid || getppid_of(pid) == adopt[j].pid)
					break;
			}
			if (j == nadopt)
				continue;
			if (!XGetWindowAttributes(dpy, children[i], &wa) ||
			    wa.map_state != IsViewable)
				continue;
			manage(children[i]);
			deladopt(j);
		}
		XFree(children);
	}

	/* give up on children that never showed a window */
	for (j = 0; j < nadopt; j++) {
		if (++adopt[j].tries >= ADOPT_TRIES) {
			deladopt(j);
			j--;
		}
	}
}

/* Start (or restart) the msgwait countdown. */
void
msgstart(void)
{
	struct timespec now;

	if (msgwait <= 0) {
		msgtimer = False;
		return;
	}
	clock_gettime(CLOCK_MONOTONIC, &now);
	msgdeadline = now;
	msgdeadline.tv_sec += msgwait;
	msgtimer = True;
}

/* Milliseconds until the msgwait deadline, or -1 if no countdown is running. */
int
msgtimeout(void)
{
	struct timespec now;
	long ms;

	if (!msgtimer)
		return -1;
	clock_gettime(CLOCK_MONOTONIC, &now);
	ms = (msgdeadline.tv_sec - now.tv_sec) * 1000 +
	     (msgdeadline.tv_nsec - now.tv_nsec) / 1000000;
	return ms < 0 ? 0 : (int)ms;
}

/* Hide the message or popup if its msgwait deadline has passed. */
void
msgexpire(void)
{
	if (!msgtimer || msgtimeout() > 0)
		return;
	msgtimer = False;
	if (fnummode == 2)
		hidefnums();
	if (hasmsg || showpop) {
		hasmsg = False;
		showlist = False;
		hidepopup();
		drawbar();
	}
}

void
run(void)
{
	XEvent ev;
	struct pollfd pfd = { ConnectionNumber(dpy), POLLIN, 0 };
	int timeout;

	/* main event loop */
	XSync(dpy, False);
	drawbar();
	if (doinitspawn == True)
		spawn(NULL);

	while (running) {
		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			if (handler[ev.type])
				(handler[ev.type])(&ev); /* call handler */
		}
		msgexpire();
		timeout = nadopt > 0 ? ADOPT_INTERVAL : -1;
		if (msgtimer) {
			int m = msgtimeout();

			if (timeout < 0 || m < timeout)
				timeout = m;
		}
		if (poll(&pfd, 1, timeout) == 0 && nadopt > 0)
			adoptscan();
	}
}

void
sendxembed(Client *c, long msg, long detail, long d1, long d2)
{
	XEvent e = { 0 };

	e.xclient.window = c->win;
	e.xclient.type = ClientMessage;
	e.xclient.message_type = wmatom[XEmbed];
	e.xclient.format = 32;
	e.xclient.data.l[0] = CurrentTime;
	e.xclient.data.l[1] = msg;
	e.xclient.data.l[2] = detail;
	e.xclient.data.l[3] = d1;
	e.xclient.data.l[4] = d2;
	XSendEvent(dpy, c->win, False, NoEventMask, &e);
}

void
setcmd(int argc, char *argv[], int replace)
{
	int i;

	cmd = ecalloc(argc + 3, sizeof(*cmd));
	if (argc == 0)
		return;
	for (i = 0; i < argc; i++)
		cmd[i] = argv[i];
	cmd[replace > 0 ? replace : argc] = winid;
	cmd_append_pos = argc + !replace;
	cmd[cmd_append_pos] = cmd[cmd_append_pos + 1] = NULL;
}

void
setup(void)
{
	int bitm, tx, ty, tw, th, dh, dw, isfixed;
	XWMHints *wmh;
	XClassHint class_hint;
	XSizeHints *size_hint;
	struct sigaction sa;

	/* do not transform children into zombies when they terminate */
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_NOCLDSTOP | SA_NOCLDWAIT | SA_RESTART;
	sa.sa_handler = SIG_IGN;
	sigaction(SIGCHLD, &sa, NULL);

	/* clean up any zombies that might have been inherited */
	while (waitpid(-1, NULL, WNOHANG) > 0);

	/* init screen */
	screen = DefaultScreen(dpy);
	root = RootWindow(dpy, screen);
	initfont(font);
	bh = dc.h = dc.font.height + 2 + 2 * barpadding_y;

	/* init atoms */
	wmatom[WMDelete] = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
	wmatom[WMFullscreen] = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN",
	                                   False);
	wmatom[WMName] = XInternAtom(dpy, "_NET_WM_NAME", False);
	wmatom[WMPid] = XInternAtom(dpy, "_NET_WM_PID", False);
	wmatom[WMProtocols] = XInternAtom(dpy, "WM_PROTOCOLS", False);
	wmatom[WMState] = XInternAtom(dpy, "_NET_WM_STATE", False);
	wmatom[XEmbed] = XInternAtom(dpy, "_XEMBED", False);

	/* init appearance */
	wx = 0;
	wy = 0;
	ww = 800;
	wh = 600;
	isfixed = 0;

	if (geometry) {
		tx = ty = tw = th = 0;
		bitm = XParseGeometry(geometry, &tx, &ty, (unsigned *)&tw,
		                      (unsigned *)&th);
		if (bitm & XValue)
			wx = tx;
		if (bitm & YValue)
			wy = ty;
		if (bitm & WidthValue)
			ww = tw;
		if (bitm & HeightValue)
			wh = th;
		if (bitm & XNegative && wx == 0)
			wx = -1;
		if (bitm & YNegative && wy == 0)
			wy = -1;
		if (bitm & (HeightValue | WidthValue))
			isfixed = 1;

		dw = DisplayWidth(dpy, screen);
		dh = DisplayHeight(dpy, screen);
		if (wx < 0)
			wx = dw + wx - ww - 1;
		if (wy < 0)
			wy = dh + wy - wh - 1;
	}

	dc.norm[ColBG] = getcolor(normbgcolor);
	dc.norm[ColFG] = getcolor(normfgcolor);
	dc.sel[ColBG] = getcolor(selbgcolor);
	dc.sel[ColFG] = getcolor(selfgcolor);
	dc.urg[ColBG] = getcolor(urgbgcolor);
	dc.urg[ColFG] = getcolor(urgfgcolor);
	dc.drawable = XCreatePixmap(dpy, root, ww, wh,
	                            DefaultDepth(dpy, screen));
	dc.gc = XCreateGC(dpy, root, 0, 0);

	win = XCreateSimpleWindow(dpy, root, wx, wy, ww, wh, 0,
	                          dc.norm[ColFG].pixel, dc.norm[ColBG].pixel);
	XMapRaised(dpy, win);
	XSelectInput(dpy, win, SubstructureNotifyMask | FocusChangeMask |
	             ButtonPressMask | ExposureMask | KeyPressMask |
	             PropertyChangeMask | StructureNotifyMask |
	             SubstructureRedirectMask);
	xerrorxlib = XSetErrorHandler(xerror);

	popwin = XCreateSimpleWindow(dpy, root, 0, 0, 1, 1, barborder,
	                             getcolor(bordercolor).pixel,
	                             dc.norm[ColBG].pixel);
	{
		XSetWindowAttributes pa;

		pa.override_redirect = True;
		XChangeWindowAttributes(dpy, popwin, CWOverrideRedirect, &pa);
	}
	XSelectInput(dpy, popwin, ExposureMask);

	class_hint.res_name = wmname;
	class_hint.res_class = "tabbed";
	XSetClassHint(dpy, win, &class_hint);

	size_hint = XAllocSizeHints();
	if (!isfixed) {
		size_hint->flags = PSize | PMinSize;
		size_hint->height = wh;
		size_hint->width = ww;
		size_hint->min_height = bh + 1;
	} else {
		size_hint->flags = PMaxSize | PMinSize;
		size_hint->min_width = size_hint->max_width = ww;
		size_hint->min_height = size_hint->max_height = wh;
	}
	wmh = XAllocWMHints();
	XSetWMProperties(dpy, win, NULL, NULL, NULL, 0, size_hint, wmh, NULL);
	XFree(size_hint);
	XFree(wmh);

	XSetWMProtocols(dpy, win, &wmatom[WMDelete], 1);

	snprintf(winid, sizeof(winid), "%lu", win);
	setenv("XEMBED", winid, 1);

	framenorm = getcolor(framecolor).pixel;
	framesel = getcolor(frameselcolor).pixel;

	rootframe = curframe = newframe(NULL);
	arrange();
	nextfocus = foreground;
	refocus();
}

void
spawn(const Arg *arg)
{
	struct sigaction sa;

	pid_t pid = fork();

	if (pid > 0) {
		addadopt(pid);
		return;
	}
	if (pid == 0) {
		if(dpy)
			close(ConnectionNumber(dpy));

		setsid();

		sigemptyset(&sa.sa_mask);
		sa.sa_flags = 0;
		sa.sa_handler = SIG_DFL;
		sigaction(SIGCHLD, &sa, NULL);

		if (arg && arg->v) {
			execvp(((char **)arg->v)[0], (char **)arg->v);
			fprintf(stderr, "%s: execvp %s", argv0,
			        ((char **)arg->v)[0]);
		} else {
			cmd[cmd_append_pos] = NULL;
			execvp(cmd[0], cmd);
			fprintf(stderr, "%s: execvp %s", argv0, cmd[0]);
		}
		perror(" failed");
		exit(0);
	}
}

int
textnw(const char *text, unsigned int len)
{
	XGlyphInfo ext;
	XftTextExtentsUtf8(dpy, dc.font.xfont, (XftChar8 *) text, len, &ext);
	return ext.xOff;
}

void
unmanage(int c)
{
	Client *dead;
	Frame *f;
	int i;

	if (c < 0 || c >= nclients) {
		drawbar();
		XSync(dpy, False);
		return;
	}

	if (!nclients)
		return;

	dead = clients[c];
	f = dead->frame;
	if (f)
		f->client = NULL;
	if (lastclient == dead)
		lastclient = NULL;
	if (focused == dead)
		focused = NULL;
	free(dead);
	memmove(&clients[c], &clients[c + 1],
	        sizeof(Client *) * (nclients - c - 1));
	nclients--;
	if (nclients > 0)
		clients = erealloc(clients, sizeof(Client *) * nclients);

	if (nclients <= 0) {
		if (closelastclient)
			running = False;
		else if (fillagain && running)
			spawn(NULL);
	} else if (f && !f->client) {
		/* the frame lost its window: show a hidden one in its place */
		for (i = 0; i < nclients; i++) {
			if (!clients[i]->frame) {
				setframeclient(f, clients[i]);
				break;
			}
		}
	}

	arrange();
	refocus();
}

void
unmapnotify(const XEvent *e)
{
	const XUnmapEvent *ev = &e->xunmap;
	int c;

	if ((c = getclient(ev->window)) > -1)
		unmanage(c);
}

void
updatenumlockmask(void)
{
	unsigned int i, j;
	XModifierKeymap *modmap;

	numlockmask = 0;
	modmap = XGetModifierMapping(dpy);
	for (i = 0; i < 8; i++) {
		for (j = 0; j < modmap->max_keypermod; j++) {
			if (modmap->modifiermap[i * modmap->max_keypermod + j]
			    == XKeysymToKeycode(dpy, XK_Num_Lock))
				numlockmask = (1 << i);
		}
	}
	XFreeModifiermap(modmap);
}

void
updatetitle(int c)
{
	if (!gettextprop(clients[c]->win, wmatom[WMName], clients[c]->name,
	    sizeof(clients[c]->name)))
		gettextprop(clients[c]->win, XA_WM_NAME, clients[c]->name,
		            sizeof(clients[c]->name));
	if (clients[c] == cursel())
		xsettitle(win, clients[c]->name);
	drawbar();
}

/* There's no way to check accesses to destroyed windows, thus those cases are
 * ignored (especially on UnmapNotify's).  Other types of errors call Xlibs
 * default error handler, which may call exit.  */
int
xerror(Display *dpy, XErrorEvent *ee)
{
	if (ee->error_code == BadWindow
	    || (ee->request_code == X_SetInputFocus &&
	        ee->error_code == BadMatch)
	    || (ee->request_code == X_PolyText8 &&
	        ee->error_code == BadDrawable)
	    || (ee->request_code == X_PolyFillRectangle &&
	        ee->error_code == BadDrawable)
	    || (ee->request_code == X_PolySegment &&
	        ee->error_code == BadDrawable)
	    || (ee->request_code == X_ConfigureWindow &&
	        ee->error_code == BadMatch)
	    || (ee->request_code == X_GrabButton &&
	        ee->error_code == BadAccess)
	    || (ee->request_code == X_GrabKey &&
	        ee->error_code == BadAccess)
	    || (ee->request_code == X_CopyArea &&
	        ee->error_code == BadDrawable))
		return 0;

	fprintf(stderr, "%s: fatal error: request code=%d, error code=%d\n",
	        argv0, ee->request_code, ee->error_code);
	return xerrorxlib(dpy, ee); /* may call exit */
}

void
xsettitle(Window w, const char *str)
{
	XTextProperty xtp;

	if (XmbTextListToTextProperty(dpy, (char **)&str, 1,
	    XUTF8StringStyle, &xtp) == Success) {
		XSetTextProperty(dpy, w, &xtp, wmatom[WMName]);
		XSetTextProperty(dpy, w, &xtp, XA_WM_NAME);
		XFree(xtp.value);
	}
}

void
xsetpid(void)
{
	/* XChangeProperty expects 32 bit CARDINALS of type long */
	long pid = getpid();
	XChangeProperty(dpy, win, wmatom[WMPid], XA_CARDINAL, 32,
	                PropModeReplace, (unsigned char *)&pid, 1);
}

void
usage(void)
{
	die("usage: %s [-dfksv] [-g geometry] [-n name] [-p [s+/-]pos]\n"
	    "       [-r narg] [-o color] [-O color] [-t color] [-T color]\n"
	    "       [-u color] [-U color] command...\n", argv0);
}

int
main(int argc, char *argv[])
{
	Bool detach = False;
	int replace = 0;
	char *pstr;

	ARGBEGIN {
	case 'c':
		closelastclient = True;
		fillagain = False;
		break;
	case 'd':
		detach = True;
		break;
	case 'f':
		fillagain = True;
		break;
	case 'g':
		geometry = EARGF(usage());
		break;
	case 'k':
		killclientsfirst = True;
		break;
	case 'n':
		wmname = EARGF(usage());
		break;
	case 'O':
		normfgcolor = EARGF(usage());
		break;
	case 'o':
		normbgcolor = EARGF(usage());
		break;
	case 'p':
		pstr = EARGF(usage());
		if (pstr[0] == 's') {
			npisrelative = True;
			newposition = atoi(&pstr[1]);
		} else {
			newposition = atoi(pstr);
		}
		break;
	case 'r':
		replace = atoi(EARGF(usage()));
		break;
	case 's':
		doinitspawn = False;
		break;
	case 'T':
		selfgcolor = EARGF(usage());
		break;
	case 't':
		selbgcolor = EARGF(usage());
		break;
	case 'U':
		urgfgcolor = EARGF(usage());
		break;
	case 'u':
		urgbgcolor = EARGF(usage());
		break;
	case 'v':
		die("tabbed-"VERSION", © 2009-2016 tabbed engineers, "
		    "see LICENSE for details.\n");
		break;
	default:
		usage();
		break;
	} ARGEND;

	if (argc < 1) {
		doinitspawn = False;
		fillagain = False;
	}

	setcmd(argc, argv, replace);

	if (!setlocale(LC_CTYPE, "") || !XSupportsLocale())
		fprintf(stderr, "%s: no locale support\n", argv0);
	if (!(dpy = XOpenDisplay(NULL)))
		die("%s: cannot open display\n", argv0);

	setup();
	printf("0x%lx\n", win);
	fflush(NULL);

	if (detach) {
		if (fork() == 0) {
			fclose(stdout);
		} else {
			if (dpy)
				close(ConnectionNumber(dpy));
			return EXIT_SUCCESS;
		}
	}

	xsetpid(); /* correct pid is the one after detaching */
	run();
	cleanup();
	XCloseDisplay(dpy);

	return EXIT_SUCCESS;
}
