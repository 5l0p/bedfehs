/* See LICENSE file for copyright and license details. */

/* appearance */
static const char font[]          = "monospace:size=9";
static const char *normbgcolor    = "#1c1c1c";
static const char *normfgcolor    = "#cccccc";
static const char *selbgcolor     = "#555555";
static const char *selfgcolor     = "#ffffff";
static const char *urgbgcolor     = "#111111";
static const char *urgfgcolor     = "#cc0000";
static const char *bordercolor    = "#888888";
static const char titletrim[]     = "...";
static const Bool foreground      = True;
static       Bool urgentswitch    = False;

/*
 * Where to place a new client when it is opened. When npisrelative is True,
 * then the current position is changed + newposition. If npisrelative
 * is False, then newposition is an absolute position.
 */
static int  newposition   = 0;
static Bool npisrelative  = False;

/* sdorfehs-style bar and popup defaults (adjustable at runtime via :set) */
static Bool barsticky      = True;       /* keep bar always visible */
static int  msgwait        = 5;          /* seconds before auto-hiding messages/popups (0 = never) */
static int  barpadding_x   = 6;          /* horizontal padding in bar and popup */
static int  barpadding_y   = 4;          /* vertical padding in bar and popup */
static int  barborder      = 1;          /* border width of popup window */
static int  winliststyle   = 0;          /* 0 = row (in bar), 1 = column (in popup) */
static char winfmt[128]    = "%n%s%t";   /* window list / bar format */
static char infofmt[128]   = "(%n) %t";  /* info command format */

/* frames (BSP tiling inside the window) */
static int  frameborder    = 1;          /* border width around each frame (0 with one frame) */
static const char *framecolor    = "#555555"; /* border of inactive frames */
static const char *frameselcolor = "#cccccc"; /* border of the focused frame */

/*
 * Prefix key (sdorfehs default: Control+a).
 * All commands are triggered via PREFIX_MOD+PREFIX_KEY followed by a key
 * from prefix_keys[]. No direct top-level keys are grabbed, so embedded
 * applications receive all other keystrokes untouched.
 * Can be changed at runtime via :escape <key>.
 */
#define PREFIX_MOD ControlMask
#define PREFIX_KEY XK_a

/* Terminal started by prefix key 'c' (embedded via $XEMBED). */
#define TERM_PROG "st"
#define TERM_CMD  TERM_PROG " -w \"$XEMBED\""

/* Number of prompt history entries kept for C-p / C-n recall. */
#define INPUT_MAX_HISTORY 50

/*
 * sdorfehs root keymap (keys pressed after the prefix key).
 * ShiftMask is automatically consumed for shifted characters (:, !, ?, A, K),
 * so those entries use modifier 0 and work on any keyboard layout.
 */
static const PrefixKey prefix_keys[] = {
	/* modifier       keysym          command */
	/* Prefix twice -> switch to last focused window; prefix unshifted -> send literal prefix */
	{ PREFIX_MOD,     PREFIX_KEY,     "other" },
	{ 0,              PREFIX_KEY,     "meta" },

	/* Abort command mode */
	{ ControlMask,    XK_g,           "abort" },

	/* Select window by number (0-9) or blank (-) */
	{ 0,              XK_0,           "select 0" },
	{ 0,              XK_1,           "select 1" },
	{ 0,              XK_2,           "select 2" },
	{ 0,              XK_3,           "select 3" },
	{ 0,              XK_4,           "select 4" },
	{ 0,              XK_5,           "select 5" },
	{ 0,              XK_6,           "select 6" },
	{ 0,              XK_7,           "select 7" },
	{ 0,              XK_8,           "select 8" },
	{ 0,              XK_9,           "select 9" },
	{ 0,              XK_minus,       "select -" },

	/* Rename current window */
	{ 0,              XK_A,           "title" },
	{ ControlMask,    XK_A,           "title" },

	/* Force-kill current window (XKillClient) */
	{ 0,              XK_K,           "kill" },
	{ ControlMask,    XK_K,           "kill" },

	/* Gracefully close current window (WM_DELETE_WINDOW) */
	{ 0,              XK_k,           "delete" },
	{ ControlMask,    XK_k,           "delete" },

	/* Next window (shown in the current frame) */
	{ 0,              XK_n,           "next" },
	{ ControlMask,    XK_n,           "next" },
	{ 0,              XK_space,       "next" },
	{ ControlMask,    XK_space,       "next" },
	{ 0,              XK_Return,      "next" },
	{ ControlMask,    XK_Return,      "next" },

	/* Previous window */
	{ 0,              XK_p,           "prev" },
	{ ControlMask,    XK_p,           "prev" },

	/* Split current frame: vsplit = top/bottom, hsplit = left/right */
	{ 0,              XK_s,           "vsplit" },
	{ ControlMask,    XK_s,           "vsplit" },
	{ 0,              XK_S,           "hsplit" },
	{ ControlMask,    XK_S,           "hsplit" },

	/* Remove current frame (its window is hidden, not closed) */
	{ 0,              XK_R,           "remove" },

	/* Keep only the current frame */
	{ 0,              XK_Q,           "only" },

	/* Focus frames: next / last / directional */
	{ 0,              XK_Left,        "focusleft" },
	{ 0,              XK_Right,       "focusright" },
	{ 0,              XK_Up,          "focusup" },
	{ 0,              XK_Down,        "focusdown" },

	/* Exchange current window with the neighbor frame (focus follows) */
	{ ControlMask,    XK_Left,        "exchangeleft" },
	{ ControlMask,    XK_Right,       "exchangeright" },
	{ ControlMask,    XK_Up,          "exchangeup" },
	{ ControlMask,    XK_Down,        "exchangedown" },

	/* Swap contents of current and last focused frame */
	{ 0,              XK_x,           "swap" },
	{ ControlMask,    XK_x,           "swap" },

	/* Frame select (digits), current frame indicator */
	{ 0,              XK_f,           "fselect" },
	{ ControlMask,    XK_f,           "fselect" },
	{ 0,              XK_F,           "curframe" },

	/* Resize mode: move split edges of the current frame */
	{ 0,              XK_r,           "resize" },
	{ ControlMask,    XK_r,           "resize" },

	/* Undo / redo layout changes */
	{ 0,              XK_u,           "undo" },
	{ ControlMask,    XK_u,           "undo" },
	{ ControlMask,    XK_underscore,  "undo" },
	{ 0,              XK_U,           "redo" },

	/* Banish mouse pointer to bottom-right corner */
	{ 0,              XK_b,           "banish" },
	{ ControlMask,    XK_b,           "banish" },

	/* Spawn embedded terminal */
	{ 0,              XK_c,           "run " TERM_CMD },
	{ ControlMask,    XK_c,           "run " TERM_CMD },

	/* Command prompt (:) and shell prompt (!) */
	{ 0,              XK_colon,       "colon" },
	{ 0,              XK_exclam,      "exec" },
	{ ControlMask,    XK_exclam,      "colon run " TERM_CMD " -e " },

	/* Window info */
	{ 0,              XK_i,           "info" },
	{ ControlMask,    XK_i,           "info" },

	/* Redisplay (dismiss popups/messages and redraw client) */
	{ 0,              XK_l,           "redisplay" },
	{ ControlMask,    XK_l,           "redisplay" },

	/* Show last message or popup again */
	{ 0,              XK_m,           "lastmsg" },
	{ ControlMask,    XK_m,           "lastmsg" },

	/* Interactive window select prompt */
	{ 0,              XK_quoteright,  "select" },
	{ ControlMask,    XK_quoteright,  "select" },

	/* Show version */
	{ 0,              XK_v,           "version" },
	{ ControlMask,    XK_v,           "version" },

	/* Toggle window list */
	{ 0,              XK_w,           "windows" },
	{ ControlMask,    XK_w,           "windows" },

	/* Focus next frame / last focused frame */
	{ 0,              XK_Tab,         "focus" },
	{ Mod1Mask,       XK_Tab,         "focuslast" },



	/* Show keybinding help popup */
	{ 0,              XK_question,    "help" },
};
