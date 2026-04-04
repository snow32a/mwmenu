#include <X11/X.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/file.h>
#include <fcntl.h>
#include <pwd.h>
#include "freetype/freetype.h"
#include "fonts.h"
#include <string.h>
#include <dirent.h>

typedef struct {
    char* name;
    char* exec;
    char* icon;
    char* type;
    char* category;
} DesktopEntry;
typedef struct{
    char* name;
    DesktopEntry* progs;
    int progcount;
} CategoryEntry;
int ParseDskFile(const char* path, DesktopEntry* entry) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        line[strlen(line)-1]='\0';
        if (strncmp(line, "Name=", 5) == 0) {
            entry->name=strdup(line+5);
        } else if (strncmp(line, "Exec=", 5) == 0) {
            entry->exec=strdup(line+5);
        } else if (strncmp(line, "Icon=", 5) == 0) {
            entry->icon=strdup(line+5);
        } else if (strncmp(line, "Type=", 5) == 0) {
            entry->type=strdup(line+5);
        } else if (strncmp(line, "Categories=", 11) == 0) {
            entry->category=strdup(line+11);
        }
    }

    fclose(f);
    return 1;
}
char** ListDskFiles(const char* dir, int* filecnt) { // STOLEN
    DIR *d = opendir(dir);
    if (!d) {
        perror("opendir failed");
        return NULL;
    }
    char** ret = malloc(sizeof(char*));
    int curSize=1;
    *filecnt=0;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        size_t len = strlen(entry->d_name);
        if (len > 8 && strcmp(entry->d_name + len - 8, ".desktop") == 0) {
            char* str = malloc(strlen(dir) + strlen(entry->d_name) + 2);
            sprintf(str,"%s/%s", dir, entry->d_name);
            ret[curSize-1]=str;
            (*filecnt)++;
            curSize++;
            ret = realloc(ret,sizeof(char*)*curSize);
        }
    }

    closedir(d);
    return ret;
}
typedef struct{
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
} rgba;
typedef struct{
    unsigned char r;
    unsigned char g;
    unsigned char b;
} rgb;
FT_Library ftlib;
FT_Face curFace;
void InitFreetype() { FT_Init_FreeType(&ftlib); }
void LoadFontFromPath(char *path) { FT_New_Face(ftlib, path, 0, &curFace); }
void LoadFontFromBytes(const char *bytes, size_t arrlen) {
    FT_New_Memory_Face(ftlib, (const FT_Byte *)bytes, arrlen, 0, &curFace);
}
void SetFontSize(unsigned int size) { FT_Set_Pixel_Sizes(curFace, 0, size); }

rgba *RenderRGBXText(char *text, int *w, int *h, rgb color, rgb bgcolor) {
    int pen_x = 0;
    int max_ascent = 0;
    int max_descent = 0;

    for (char *p = text; *p; p++) {
        FT_Load_Char(curFace, *p, FT_LOAD_RENDER);

        FT_GlyphSlot g = curFace->glyph;

        int ascent = g->bitmap_top;
        int descent = g->bitmap.rows - g->bitmap_top;

        if (ascent > max_ascent)
            max_ascent = ascent;

        if (descent > max_descent)
            max_descent = descent;

        pen_x += g->advance.x >> 6;
    }

    *w = pen_x;
    *h = max_ascent + max_descent;
    pen_x = 0;
    rgba *buffer = calloc(*w * *h, sizeof(rgba));
    for(int i = 0; i<(*w) * (*h); i++){
        buffer[i].r = bgcolor.r;
        buffer[i].g = bgcolor.g;
        buffer[i].b = bgcolor.b;
    }
    for (char *p = text; *p; p++) {
        FT_Load_Char(curFace, *p, FT_LOAD_RENDER);

        FT_GlyphSlot g = curFace->glyph;

        int x = pen_x + g->bitmap_left;
        int y = max_ascent - g->bitmap_top;

        for (int row = 0; row < g->bitmap.rows; row++) {
            for (int col = 0; col < g->bitmap.width; col++) {
                int dst_x = x + col;
                int dst_y = y + row;

                int dst_index = dst_y * (*w) + dst_x;
                int src_index = row * g->bitmap.pitch + col;

                unsigned char alpha = g->bitmap.buffer[src_index];
                unsigned char inv_alpha = 255 - alpha;
                buffer[dst_index].r = (alpha * color.r + inv_alpha * bgcolor.r) / 255.0f;
                buffer[dst_index].g = (alpha * color.g + inv_alpha * bgcolor.g) / 255.0f;
                buffer[dst_index].b = (alpha * color.b + inv_alpha * bgcolor.b) / 255.0f;
            }
        }

        pen_x += g->advance.x >> 6;
    }
    return buffer;
}

const char* main_cats[] = {
    "AudioVideo", "Development", "Education", "Game",
    "Graphics", "Network", "Office", "Settings",
    "System", "Utility", "X-Wine", NULL
};

const char* render_cats[] = {
    "Multimedia", "Development", "Education", "Games",
    "Graphics", "Networking", "Office", "Settings",
    "System", "Utility", "Wine", NULL
};
const int cat_priority[] = {
    5,  // AudioVideo
    9,  // Development
    7,  // Education
    8,  // Game
    6,  // Graphics
    6,  // Network
    6,  // Office
    3,  // Settings
    4,  // System
    2,  // Utility
    7,  // Wine
};

char* GetDskCatName(char* str) {
    char* tok = str;
    char* oldtok = str;
    char* segm = str;
    int isDef = 0;
    int priortable[sizeof(cat_priority)/sizeof(int)];
    memset(priortable, 0, sizeof(priortable));
    while(tok){
        oldtok=tok;
        tok=strchr(tok,';');
        if(!tok){
            break;
        }
        segm=oldtok;
        *tok='\0';
        tok++;
        // printf("%s ",segm);
        for(int i = 0; main_cats[i]!=NULL; i++){
            if(strcmp(segm,main_cats[i])==0){
                isDef=1;
                priortable[i]+=cat_priority[i];
            }
        }
    }
    // printf("\n");
    if(isDef == 1){
        int max=0;
        int maxwhere;
        for(int i = 0; i<sizeof(cat_priority)/sizeof(int);i++){
            if(priortable[i]>max){
                max=priortable[i];
                maxwhere=i;
            }
        }
        return strdup(render_cats[maxwhere]);
    }else{
        return strdup(str);
    }
}
char** catnames;
int catsize=0;
rgba* catfb;
struct ListViewInt{
    int scrollval;
    int x, y, w, h;
    int selectedi;
    char** data;
    int datacount;
    rgba bgcolor;
    rgba textcolor;
    rgba itemoddcolor;
    rgba itemevencolor;
    void (*cb)(struct ListViewInt*);
}; //for later when i make a GUI library, i alr got a strong listview here that ill reuse in it
typedef struct ListViewInt* ListView;
void RenderListView(rgba* fb, int scrollval, int hovered, int hoverx, int hovery, ListView lv){
    for(int i = 0; i < lv->w*lv->h; i++)
        fb[i] = (rgba){0,0,0,0};
    unsigned char color;
    for(int i = lv->scrollval; i < lv->datacount; i++){
        int drawY = (i - lv->scrollval) * 30;
        if(drawY >= lv->h) break;

        for(int y = drawY; y < drawY+30; y++){
            for(int x = 0; x < lv->w; x++){
                if(y < lv->h){
                    color = (i % 2 == 0) ? 24 : 12;
                    if(hovered && hovery > drawY && hovery < drawY+30) color += 8;
                    if(i == lv->selectedi) color += 32;
                    fb[y*lv->w+x] = (rgba){color, color, color, 255};
                }
            }
        }

        if(lv->data[i]){
            int wa, ha;
            rgba* rndName = RenderRGBXText(lv->data[i], &wa, &ha, (rgb){255,255,255}, (rgb){color,color,color});
            for(int y = 0; y < ha; y++){
                int dy = drawY + 30/2 - ha/2 + y;
                if(dy >= lv->h) break;
                for(int x = 0; x < wa && x < lv->w; x++)
                    fb[dy*lv->w + x + lv->w/2 - wa/2] = rndName[y*wa+x];
            }
            free(rndName);
        }
    }
}
void HandleListViewClick(ListView lv, int x, int y){
    int elem = y/30+lv->scrollval;
    lv->selectedi = elem;
    lv->cb(lv);

}
ListView CreateListView(int x, int y, int w, int h, char** data, int datacount, rgba bgcolor, rgba textcolor, rgba itemoddcolor, rgba itemevencolor, void* cb){
    ListView retval = malloc(sizeof(struct ListViewInt));
    retval->x = x;
    retval->y = y;
    retval->w = w;
    retval->h = h;
    retval->selectedi=-1;
    retval->scrollval=0;
    retval->data = data;
    retval->datacount = datacount;
    retval->bgcolor = bgcolor;
    retval->textcolor = textcolor;
    retval->itemoddcolor = itemoddcolor;
    retval->itemevencolor = itemevencolor;
    retval->cb = cb;
    return retval;
}
ListView progls;
CategoryEntry* categories = NULL;
DesktopEntry* curlist = NULL;
Window wnd;
Display *dpy;
void catlscb(ListView ls){
    progls->selectedi=-1;
    progls->datacount = categories[ls->selectedi].progcount;
    if(progls->data)
        free(progls->data);
    if(curlist)
        free(curlist);
    progls->data = malloc(progls->datacount*sizeof(char*));
    curlist = malloc(progls->datacount*sizeof(DesktopEntry));
    for(int i = 0; i<progls->datacount;i++){
        progls->data[i]=categories[ls->selectedi].progs[i].name;
        curlist[i]=categories[ls->selectedi].progs[i];
    }
}
void proglscb(ListView ls){
    pid_t pid = fork();
    if (pid == 0) {
        char *prog = curlist[ls->selectedi].exec;
        execl("/bin/sh", "sh", "-c", prog, (char *)NULL);
    } else {
        // Parent process
        XDestroyWindow(dpy,wnd);
    }

}
int main() {
    const char *lockfile = "/tmp/mwmenu.lock";

    int fd = open(lockfile, O_CREAT | O_RDWR, 0666);
    if (fd == -1) {
        system("pkill mwmenu");
        exit(1);
    }
    if (flock(fd, LOCK_EX | LOCK_NB) == -1) {
        system("pkill mwmenu");
        exit(1);
    }

    InitFreetype();
    LoadFontFromBytes(URWGothic_Book,URWGothic_Book_Len);
    SetFontSize(16);
    int cnt;
    char** dskpaths = ListDskFiles("/usr/share/applications",&cnt);
    int catcount = 0;

    if (dskpaths) {
        for (int i = 0; i < cnt; i++) {
            DesktopEntry dsk = {0};
            if (ParseDskFile(dskpaths[i], &dsk)) {
                if (dsk.type && strcmp(dsk.type, "Application") == 0 && dsk.category) {
                    char* catname = GetDskCatName(dsk.category);

                    int catidx = -1;
                    for (int j = 0; j < catcount; j++) {
                        if (strcmp(categories[j].name, catname) == 0) {
                            catidx = j;
                            break;
                        }
                    }
                    if (catidx == -1) {
                        categories = realloc(categories, (catcount + 1) * sizeof(CategoryEntry));
                        categories[catcount].name = catname;
                        categories[catcount].progs = NULL;
                        categories[catcount].progcount = 0;
                        catidx = catcount++;
                    } else {
                        free(catname);
                    }

                    CategoryEntry* cat = &categories[catidx];
                    cat->progs = realloc(cat->progs, (cat->progcount + 1) * sizeof(DesktopEntry));
                    cat->progs[cat->progcount++] = dsk;
                }
            }
            free(dskpaths[i]);
        }
        free(dskpaths);
    }

    catnames = malloc(catcount * sizeof(char*));
    for (int i = 0; i < catcount; i++)
        catnames[i] = categories[i].name;

    struct passwd *pw = getpwuid(getuid());
    printf("%s\n",pw->pw_name);
    XSetWindowAttributes attrs;
    Atom wm_type_menu;
    Atom wm_window_type;

    // Open connection to X server
    dpy = XOpenDisplay(NULL);
    int screen=DefaultScreen(dpy);
    if (dpy == NULL) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    // Create menu window
    attrs.override_redirect = True;  // Menu typically overrides window manager
    attrs.background_pixel = WhitePixel(dpy, DefaultScreen(dpy));

    wnd = XCreateWindow(
        dpy,
        DefaultRootWindow(dpy),
                                0, XDisplayHeight(dpy,0)-480-30, 320, 480,  // x, y, width, height
                                0,                    // border width
                                CopyFromParent,       // depth
                                InputOutput,          // class
                                CopyFromParent,       // visual
                                CWOverrideRedirect | CWBackPixel,  // value mask
                                &attrs
    );

    wm_type_menu = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", False);
    wm_window_type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    XChangeProperty(
        dpy,
        wnd,
        wm_window_type,
        XA_ATOM,
        32,
        PropModeReplace,
        (unsigned char *)&wm_type_menu,
                    1
    );
    GC gc = XCreateGC(dpy,wnd,0,NULL);
    XSelectInput(dpy, wnd, ExposureMask | ButtonPressMask | KeyPressMask | FocusChangeMask | PointerMotionMask);

    XMapWindow(dpy, wnd);

    XFlush(dpy);
    int w;
    int h;
    rgba* rndName = RenderRGBXText(pw->pw_name,&w,&h,(rgb){255,255,255},(rgb){0x18,0x18,0x18});
    catfb = malloc(128*(480-64)*4);
    rgba* progfb = malloc((320-128)*(480-64)*4);
    XImage* XrndName = XCreateImage(dpy, DefaultVisual(dpy, screen),
                 DefaultDepth(dpy, screen), ZPixmap, 0, (char *)rndName,
                                    w, h, 32, 0);
    XImage* Xcatfb = XCreateImage(dpy, DefaultVisual(dpy, screen),
                                    DefaultDepth(dpy, screen), ZPixmap, 0, (char *)catfb,
                                  128, 480-64, 32, 0);
    XImage* Xprogfb = XCreateImage(dpy, DefaultVisual(dpy, screen),
                                  DefaultDepth(dpy, screen), ZPixmap, 0, (char *)progfb,
                                  320-128, 480-64, 32, 0);
    XEvent event;
    int isRunning=1;
    XSetInputFocus(dpy, wnd, RevertToPointerRoot, CurrentTime);
    ListView catls = CreateListView(0,0,128,480-64,catnames,catcount,(rgba){0,0,0,0},(rgba){0,0,0,0},(rgba){0,0,0,0},(rgba){0,0,0,0},catlscb);
    progls = CreateListView(0,0,320-128,480-64,NULL,0,(rgba){0,0,0,0},(rgba){0,0,0,0},(rgba){0,0,0,0},(rgba){0,0,0,0},proglscb);
    while(isRunning){
        XNextEvent(dpy,&event);
        switch(event.type){
            case Expose:{
                XSetForeground(dpy,gc,0xFF161616);
                XFillRectangle(dpy,wnd,gc,0,0,320,64);
                XSetForeground(dpy,gc,0xFF080808);
                XFillRectangle(dpy,wnd,gc,320-128,64,128,480-64);
                XSetForeground(dpy,gc,0xFF000000);
                XFillRectangle(dpy,wnd,gc,0,64,320-128,480-64);
                XPutImage(dpy,wnd,gc,XrndName,0,0,32,32-h/2,w,h);
                RenderListView(catfb,0,0,0,0,catls);
                XPutImage(dpy,wnd,gc,Xcatfb,0,0,320-128,64,128,480-64);
                RenderListView(progfb,0,0,0,0,progls);
                XPutImage(dpy,wnd,gc,Xprogfb,0,0,0,64,320-128,480-64);
                break;
            }
            case FocusOut:{
                isRunning=0;
                break;
            }
            case MotionNotify:
                if(event.xmotion.x > 320-128 && event.xmotion.y>64){
                    RenderListView(catfb,0,1,event.xmotion.x-320+128,event.xmotion.y-64,catls);
                    XPutImage(dpy,wnd,gc,Xcatfb,0,0,320-128,64,128,480-64);
                }
                else if(event.xmotion.y>64){
                    RenderListView(progfb,0,1,event.xmotion.x,event.xmotion.y-64,progls);
                    XPutImage(dpy,wnd,gc,Xprogfb,0,0,0,64,320-128,480-64);
                }
                break;
            case ButtonPress:
                if(event.xbutton.button == Button4 || event.xbutton.button == Button5){
                    int dir = (event.xbutton.button == Button4) ? -1 : 1;
                    if(event.xbutton.x > 320-128 && event.xbutton.y > 64){
                        catls->scrollval = catls->scrollval + dir;
                        if(catls->scrollval < 0) catls->scrollval = 0;
                        if(catls->scrollval > catls->datacount-1) catls->scrollval = catls->datacount-1;
                        RenderListView(catfb,catls->scrollval,0,0,0,catls);
                        XPutImage(dpy,wnd,gc,Xcatfb,0,0,320-128,64,128,480-64);
                    } else if(event.xbutton.y > 64){
                        progls->scrollval = progls->scrollval + dir;
                        if(progls->scrollval < 0) progls->scrollval = 0;
                        if(progls->scrollval > progls->datacount-1) progls->scrollval = progls->datacount-1;
                        RenderListView(progfb,progls->scrollval,0,0,0,progls);
                        XPutImage(dpy,wnd,gc,Xprogfb,0,0,0,64,320-128,480-64);
                    }
                    break;
                }
                if(event.xbutton.x > 320-128 && event.xbutton.y>64){
                    HandleListViewClick(catls,event.xbutton.x-320+128,event.xbutton.y-64);

                    RenderListView(catfb,0,1,event.xbutton.x-320+128,event.xbutton.y-64,catls);
                    RenderListView(progfb,0,0,event.xbutton.x-320+128,event.xbutton.y-64,progls);
                    XPutImage(dpy,wnd,gc,Xcatfb,0,0,320-128,64,128,480-64);
                    XPutImage(dpy,wnd,gc,Xprogfb,0,0,0,64,320-128,480-64);
                }
                else if(event.xbutton.y>64){
                    HandleListViewClick(progls,event.xbutton.x,event.xbutton.y-64);
                    RenderListView(progfb,0,0,event.xbutton.x,event.xbutton.y-64,progls);
                    XPutImage(dpy,wnd,gc,Xprogfb,0,0,0,64,320-128,480-64);
                }
            case FocusIn:{
                isRunning=1;
                break;
            }
        }
    }
    XDestroyWindow(dpy,wnd);
    return 0;
}
