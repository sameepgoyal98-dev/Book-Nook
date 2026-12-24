#include "store.h"
#include "share.h"

enum Control {
    OPEN=101, SHELF, LOOK, MARKS, PREV, NEXT, ROTATE, HIGHLIGHT, GOTO, PGEDIT, FOOT, BRAND, TITLE, INTRO_OPEN,
    READER, CANVAS, DISCUSS, DEFINE, WORD, SEARCHWORD, CANCELWORD, LIB_LIST, LIB_GO, LIB_BACK, LIB_PREVIOUS, LIB_NEXT, LIB_HEAD
};
enum {LOOK_SMALL=1001, LOOK_BIG, LOOK_RESET, LOOK_LIGHT, LOOK_PAPER, LOOK_NIGHT, LOOK_WARM=1010, MARK_TOGGLE=1030, MARK_LIST};
#define CHILD 0x40000000u
#define VISIBLE 0x10000000u
#define TABSTOP 0x00010000u
#define MULTILINE 0x0004u
#define READONLY_STYLE 0x0800u
#define VSCROLL 0x00200000u
#define HSCROLL 0x00100000u
#define MSG_FONT 0x0030
#define WM_COMMAND 0x0111
#define EMPTY_GRAY rgb(91,105,97)
static H mainWin,instance,ctrl[256],fontUI,fontBody,fontTitle,fontSub,fontBook,brushBg,brushPaper,brushPanel;
static Record current;
static Book layoutBook;
static Picture picture;
static D *tinted;
static Rect readArea,bookPage;
enum {INDEX_BUTTON=160, FOCUS_BUTTON, COPY_BUTTON, FOCUS_PROGRESS=168};
static int showProgress;
static int focusMode, sliceStart, sliceEnd, sectionLength, previousSlice;
static Rect windowBeforeFocus;
static I styleBeforeFocus;
static int hasBook,seq,total,picker,ready,dpi=96,padX,padY,dragging;
static Point dragStart,dragEnd;
static int scrollX,scrollY,scaledWidth,scaledHeight,loading,moving;
static U gdiToken;
static D bg,paper,ink,muted,panel,accent,edgeColor;
static W*message;
static int didOpen,lookupOpen,shareAfterLink;
static void link_chat(int shareAfter);
static W *startupPath;
static WndProc oldReader;
static W *edit_string(H h){
    int n=GetWindowTextLengthW(h);W*s=calloc((size_t)n+1,sizeof(W));if(s)GetWindowTextW(h,s,n+1);return s;
}
static int unit(int x){return (int)((int64_t)x*dpi/96);}
static int base_units(int x){return (int)((int64_t)x*96/dpi);}
static void rectfill(H dc,Rect r,D color){H b=CreateSolidBrush(color);FillRect(dc,&r,b);DeleteObject(b);}
static void note(const W*s){free(message);message=dupw(s);if(ctrl[FOOT])SetWindowTextW(ctrl[FOOT],s?s:L"");}
static void place(int id,int x,int y,int w,int h){
    MoveWindow(ctrl[id],x,y,imax(1,w),imax(1,h),1);ShowWindow(ctrl[id],5);
}
static void visible(int id,int yes){if(ctrl[id])ShowWindow(ctrl[id],yes?5:0);}
static void hide_group(int a,int b){for(int i=a;i<=b;i++)visible(i,0);}
static H font(int logical,int weight,const W*face){return CreateFontW(-unit(logical),0,0,0,weight,0,0,0,1,0,0,5,0,face);}
static void typeface(int id,H f){SendMessageW(ctrl[id],MSG_FONT,(U)f,1);}
static int is_button(int id){switch(id){case DISCUSS:case DEFINE:case SEARCHWORD:case CANCELWORD:case OPEN:case ROTATE:case HIGHLIGHT:case SHELF:case LOOK:case MARKS:case PREV:case NEXT:case GOTO:case INTRO_OPEN:case LIB_GO:case LIB_PREVIOUS:case LIB_NEXT:case LIB_BACK:return 1;default:return 0;}}
static H control(int id,const W*cls,const W*label,D flags,D ex){
    H h=CreateWindowExW(ex,cls,label,CHILD|flags,0,0,1,1,mainWin,(H)(U)id,instance,0);
    ctrl[id]=h;return h;
}
static void button(int id,const W*name){control(id,L"BUTTON",name,TABSTOP|0xbu,0);}
static void label(int id,const W*name){control(id,L"STATIC",name,0x80u|0x4000u,0);}
static void input(int id,int multi,int ro){
    D flags=TABSTOP|0x100u|(multi?(MULTILINE|VSCROLL|0x40u|0x1000u):0x80u)|(ro?READONLY_STYLE:0);
    if(id==READER)flags&=~(VSCROLL|0x100u);
    control(id,id==READER?L"RICHEDIT50W":L"EDIT",L"",flags,id==READER?0:0x200u);
    SendMessageW(ctrl[id],0x00c5,id==PGEDIT?7:id==READER?12000000:1000000,0);
    SendMessageW(ctrl[id],0x00d3,3,PACK(unit(6),unit(6)));
}
static void palette(void){
    int theme=hasBook?current.theme:0,w=hasBook?current.warmth:1;
    if(theme==2){bg=rgb(26,32,31);panel=rgb(35,43,41);paper=rgb(37+w,40,42-3*w);ink=rgb(235,231,213-3*w);muted=rgb(176,189,180);accent=rgb(120,180,155);edgeColor=rgb(64,77,70);}
    else{bg=theme==1?rgb(234,226,208):rgb(238,242,237);panel=theme==1?rgb(247,240,225):rgb(248,250,246);
        int r=theme==1?250:255,g=theme==1?242:255,b=theme==1?223:255;paper=rgb(r,g-3*w,b-8*w);ink=rgb(39,45,41);muted=rgb(86,102,92);accent=rgb(41,87,72);edgeColor=rgb(199,207,193);}
    if(brushBg)DeleteObject(brushBg);if(brushPaper)DeleteObject(brushPaper);if(brushPanel)DeleteObject(brushPanel);
    brushBg=CreateSolidBrush(bg);brushPaper=CreateSolidBrush(paper);brushPanel=CreateSolidBrush(panel);
}
static void fonts(void){
    H prev[5]={fontUI,fontBody,fontTitle,fontSub,fontBook};
    fontUI=font(15,500,L"Segoe UI");fontBody=font(15,400,L"Segoe UI");fontSub=font(13,500,L"Segoe UI");
    fontTitle=font(21,600,L"Segoe UI");fontBook=font((25*(hasBook?current.zoom:100)+50)/100,400,L"Georgia");
    for(int i=OPEN;i<=LIB_HEAD;i++)if(ctrl[i])typeface(i,i==READER?fontBook:i==BRAND||i==LIB_HEAD?fontTitle:i==TITLE||i==FOOT?fontSub:is_button(i)?fontUI:fontBody);
    for(int i=0;i<5;i++)if(prev[i])DeleteObject(prev[i]);
}
static void tint_picture(void){
    free(tinted);tinted=0;if(!picture.pixels||!hasBook)return;
    size_t n=(size_t)picture.w*picture.h;tinted=malloc(n*4);if(!tinted)return;
    int night=current.theme==2;int bgR=paper&255,bgG=(paper>>8)&255,bgB=(paper>>16)&255;
    int fgR=ink&255,fgG=(ink>>8)&255,fgB=(ink>>16)&255;
    for(size_t i=0;i<n;i++){D v=picture.pixels[i];int b=v&255,g=(v>>8)&255,r=(v>>16)&255,a=v>>24;
        if(a<255){r=(r*a+255*(255-a))/255;g=(g*a+255*(255-a))/255;b=(b*a+255*(255-a))/255;}
        if(night){r=fgR+(bgR-fgR)*r/255;g=fgG+(bgG-fgG)*g/255;b=fgB+(bgB-fgB)*b/255;}
        else{r=r*bgR/255;g=g*bgG/255;b=b*bgB/255;}
        tinted[i]=((D)r<<16)|((D)g<<8)|(D)b;
    }
}
static void discard_picture(void){free_picture(&picture);free(tinted);tinted=0;}
static int turned,marking,markDrag;
static Point markFrom,markTo;
typedef struct {D size,mask,effects;int height,offset;D color;B charset,pitch;W face[32];unsigned short weight;short spacing;D back,locale,reserved;short style;unsigned short kerning;B extra[4];} CharacterFormat;
STATIC_ASSERT(sizeof(CharacterFormat)==116);
static void text_mark(int a,int b,int c,int d,void*ctx){
    (void)c;(void)d;(void)ctx;CharacterFormat f={0};f.size=sizeof(f);f.mask=0x04000000;f.back=current.theme==2?rgb(110,85,22):rgb(255,224,116);
    a=imax(a,sliceStart);b=imin(b,sliceEnd);if(a>=b)return;
    SendMessageW(ctrl[READER],0xb1,a-sliceStart,b-sliceStart);SendMessageW(ctrl[READER],0x444,1,(I)&f);
}
static void restore_text_marks(void){
    H reader=ctrl[READER];D a=0,b=0;SendMessageW(reader,0xb0,(U)&a,(I)&b);
    CharacterFormat f={0};f.size=sizeof(f);f.mask=0x44000000;f.effects=0x04000000;f.color=ink;
    SendMessageW(reader,0x443,0,paper);SendMessageW(reader,0xb1,0,-1);SendMessageW(reader,0x444,1,(I)&f);
    each_annotation(current.id,current.page,0,text_mark,0);SendMessageW(reader,0xb1,a,b);
}
static void image_mark(int a,int b,int c,int d,void*ctx){
    (void)ctx;if(!tinted)return;
    int x0=clampi((int)((int64_t)a*picture.w/10000),0,picture.w),x1=clampi((int)((int64_t)c*picture.w/10000),0,picture.w);
    int y0=clampi((int)((int64_t)b*picture.h/10000),0,picture.h),y1=clampi((int)((int64_t)d*picture.h/10000),0,picture.h);
    for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){D*v=tinted+(size_t)y*picture.w+x;D p=*v;
        *v=(((p>>16&255)*6+255*4)/10<<16)|(((p>>8&255)*6+210*4)/10<<8)|((p&255)*6+30*4)/10;}
}
static int rasterW,rasterH;
static void paint_marks(void){
    tint_picture();if(!tinted)return;
    each_annotation(current.id,current.page,1,image_mark,0);
    rasterW=picture.w;rasterH=picture.h;
    if(turned){D*rot=malloc((size_t)picture.w*picture.h*4);if(!rot)return;
        for(int y=0;y<picture.h;y++)for(int x=0;x<picture.w;x++)rot[(size_t)x*picture.h+picture.h-1-y]=tinted[(size_t)y*picture.w+x];
        free(tinted);tinted=rot;rasterW=picture.h;rasterH=picture.w;}
}
static Point norm_point(Point p){
    int x=clampi((int)((int64_t)(p.x-padX)*10000/imax(1,scaledWidth)),0,10000);
    int y=clampi((int)((int64_t)(p.y-padY)*10000/imax(1,scaledHeight)),0,10000);
    return turned?(Point){y,10000-x}:(Point){x,y};
}
static void snapshot_offset(void){
    if(!hasBook||loading||picker)return;
    if(picture.pixels){Rect r;GetClientRect(ctrl[CANVAS],&r);int span=imax(0,scaledHeight-r.b);current.scroll=span?clampi((int)((int64_t)scrollY*10000/span),0,10000):0;}
    else if(current.kind!=K_PDF&&layoutBook.count&&layoutBook.items[current.page].image<0)
        current.scroll=100000+sliceStart;
}
static void flush(void){
    if(!hasBook)return;
    snapshot_offset();
    if(!save_position(&current))note(L"Book Nook could not save your reading position.");
}
static void refresh_footer(void){
    if(!hasBook){SetWindowTextW(ctrl[TITLE],L"");return;}
    W pageStr[30],allPages[40];
    _snwprintf(pageStr,29,L"%d",current.page+1);SetWindowTextW(ctrl[PGEDIT],pageStr);
    _snwprintf(allPages,39,L"of %d",total);SetWindowTextW(ctrl[GOTO],total?allPages:L"Go");
    EnableWindow(ctrl[PREV],!loading&&(current.page>0||sliceStart>0));
    EnableWindow(ctrl[NEXT],!loading&&(current.page+1<total||sliceEnd<sectionLength));
    SetWindowTextW(ctrl[MARKS],mark_present(current.id,current.page)?L"★ Bookmarks":L"☆ Bookmarks");
    if(!focusMode)SetWindowTextW(ctrl[TITLE],current.title);
}
static void idle_status(void){
    if(!hasBook){note(L"");return;}
    if(loading){note(L"Opening page…");return;}
    if(current.kind!=K_PDF&&layoutBook.count&&layoutBook.items[current.page].title&&*layoutBook.items[current.page].title)
        note(layoutBook.items[current.page].title);
    else note(current.kind==K_PDF?L"PDF":current.kind==K_EPUB?L"EPUB":L"Plain text");
}
static void scroll_bars(int restore){
    H view=ctrl[CANVAS];Rect r;GetClientRect(view,&r);int w=r.r,h=r.b;
    if(w<=0||h<=0)return;
    if(!picture.pixels){scaledWidth=scaledHeight=scrollX=scrollY=0;}
    else{
        double sx=(double)imax(1,w-unit(20))/imax(1,rasterW),sy=(double)imax(1,h-unit(18))/imax(1,rasterH);
        double scale=(sx<sy?sx:sy)*current.zoom/100.0;
        scaledWidth=imax(1,(int)(rasterW*scale+0.5));scaledHeight=imax(1,(int)(rasterH*scale+0.5));
        if(restore)scrollY=(int)((int64_t)imax(0,scaledHeight-h)*clampi(current.scroll,0,10000)/10000);
        scrollY=clampi(scrollY,0,imax(0,scaledHeight-h));scrollX=clampi(scrollX,0,imax(0,scaledWidth-w));
    }
    /* Keep scrollbar gutters stable when fitting the entire page. */
    ScrollInfo si={sizeof(si),1|2|4|8,0,imax(0,scaledWidth-1),(D)w,scrollX,0};SetScrollInfo(view,0,&si,1);
    si.max=imax(0,scaledHeight-1);si.page=(D)h;si.pos=scrollY;SetScrollInfo(view,1,&si,1);
    padX=imax(0,(w-scaledWidth)/2)-scrollX;padY=imax(0,(h-scaledHeight)/2)-scrollY;
    bookPage=(Rect){padX,padY,padX+scaledWidth,padY+scaledHeight};
    InvalidateRect(view,0,0);
}
/* Measure wrapped lines with the same RichEdit control used for reading. */
static void fit_text(void){
    H h=ctrl[READER];Leaf *leaf=&layoutBook.items[current.page];
    W *content=calloc(wcslen(leaf->text)+4,sizeof(W));if(!content)return;
    int n=0;
    for(const W *p=leaf->text;*p;p++){
        if(*p=='\r'&&p[1]=='\n')p++;
        content[n++]=*p=='\n'?'\r':*p;
    }
    content[n]='\r';content[n+1]='X';
    SendMessageW(h,0x000b,0,0);SetWindowTextW(h,content);
    Rect area;SendMessageW(h,0xb2,0,(I)&area);
    int count=(int)SendMessageW(h,0xba,0,0);
    int anchor=current.scroll>=100000?current.scroll-100000:
        imax(0,(int)SendMessageW(h,0xbb,clampi(current.scroll,0,imax(0,count-2)),0));
    anchor=clampi(anchor,0,imax(0,n-1));
    sliceStart=previousSlice=0;sectionLength=sliceEnd=n;
    Point first={0};SendMessageW(h,0x400+38,(U)&first,0);
    int origin=first.y;
    for(int line=1;line<count;line++){
        int at=(int)SendMessageW(h,0xbb,line,0);Point point={0};
        SendMessageW(h,0x400+38,(U)&point,at);
        if(point.y-origin<=area.b-area.t-2)continue;
        int cut=(int)SendMessageW(h,0xbb,line-1,0);
        if(cut<=sliceStart)cut=at;
        if(cut>=n)break;
        if(cut>anchor){sliceEnd=cut;break;}
        previousSlice=sliceStart;sliceStart=cut;
        Point start={0};SendMessageW(h,0x400+38,(U)&start,cut);origin=start.y;
    }
    content[sliceEnd]=0;SetWindowTextW(h,content+sliceStart);free(content);
    current.scroll=100000+sliceStart;restore_text_marks();SendMessageW(h,0xb1,0,0);
    SendMessageW(h,0x000b,1,0);InvalidateRect(h,0,1);
}
#include "shelf.inc"
static void layout(void){
    if(!ready||moving)return;moving=1;
    Rect r;GetClientRect(mainWin,&r);int w=r.r,h=r.b;
    int m=unit(18),top=unit(66),bot=unit(56),bw=unit(90),g=unit(7),bh=unit(36),y=(top-bh)/2;
    int narrow=base_units(w)<780;
    if(!narrow){place(BRAND,m,y-1,unit(142),bh);place(OPEN,m+unit(150),y,unit(100),bh);place(SHELF,m+unit(250)+g,y,bw,bh);}
    else{visible(BRAND,0);place(OPEN,m,y,unit(90),bh);place(SHELF,m+unit(90)+g,y,unit(76),bh);}
    int right=w-m;
    place(MARKS,right-unit(118),y,unit(118),bh);right-=unit(118)+g;
    place(LOOK,right-unit(narrow?48:117),y,unit(narrow?48:117),bh);
    SetWindowTextW(ctrl[LOOK],narrow?L"Aa":L"Aa  Appearance");
    EnableWindow(ctrl[LOOK],hasBook);EnableWindow(ctrl[MARKS],hasBook);
    hide_group(LIB_LIST,LIB_HEAD);hide_group(COVER_FIRST,COVER_FIRST+COVER_COUNT-1);hide_group(REMOVE_FIRST,REMOVE_FIRST+COVER_COUNT-1);
    int compact=base_units(w)<950;
    if(hasBook&&!picker&&compact)bot+=unit(43);
    if(focusMode){top=0;bot=unit(32);hide_group(OPEN,MARKS);visible(BRAND,0);}
    readArea=(Rect){0,top,w,h-bot};
    int innerW=readArea.r,innerH=readArea.b-top;
    int showRead=hasBook&&!picker&&innerW>unit(180);
    int showImage=showRead&&(current.kind==K_PDF||(layoutBook.count&&layoutBook.items[current.page].image>=0));
    if(!showRead||showImage)visible(READER,0);
    if(!showImage)visible(CANVAS,0);
    visible(INTRO_OPEN,0);
    if(showRead){
        int header=focusMode?unit(44):unit(32);place(TITLE,m,top+unit(6),imax(1,innerW-unit(245)),unit(24));place(ROTATE,innerW-unit(207),top,unit(90),unit(30));place(HIGHLIGHT,innerW-unit(111),top,unit(103),unit(30));
        if(focusMode){visible(TITLE,0);visible(ROTATE,0);visible(HIGHLIGHT,0);}
        if(showImage){place(CANVAS,unit(28),top+header,innerW-unit(56),innerH-header-unit(6));scroll_bars(0);}
        else{
            int wide=imin(innerW-unit(28),unit(turned?1000:590)),left=(innerW-wide)/2;
            place(READER,left,top+header,wide,innerH-header-unit(8));Rect rr;GetClientRect(ctrl[READER],&rr);
            int margin=unit(innerW<unit(620)?18:36);rr.l+=margin;rr.r-=margin;rr.t+=unit(23);rr.b-=unit(16);
            SendMessageW(ctrl[READER],0x00b3,0,(I)&rr);fit_text();refresh_footer();
        }
    }else {visible(TITLE,0);visible(ROTATE,0);visible(HIGHLIGHT,0);}
    visible(INDEX_BUTTON,0);visible(FOCUS_BUTTON,0);visible(COPY_BUTTON,0);visible(FOCUS_PROGRESS,0);
    if(showRead&&focusMode){
        place(INDEX_BUTTON,unit(8),unit(2),unit(44),unit(40));
        place(LOOK,innerW-unit(55),unit(2),unit(46),unit(39));SetWindowTextW(ctrl[LOOK],L"Aa");
        place(COPY_BUTTON,innerW-unit(124),unit(2),unit(64),unit(39));
        const W *chapter=L"";
        if(current.kind!=K_PDF&&current.page>=0&&current.page<layoutBook.count)
            chapter=layoutBook.items[current.page].title;
        SetWindowTextW(ctrl[TITLE],chapter&&*chapter?chapter:L"");
        place(TITLE,unit(60),unit(12),imax(1,innerW-unit(190)),unit(26));
    }
    if(showRead&&!focusMode){
        visible(TITLE,0);place(INDEX_BUTTON,m,top,unit(46),unit(30));
        place(FOCUS_BUTTON,m+unit(50),top,unit(80),unit(30));
        place(COPY_BUTTON,m+unit(138),top,unit(68),unit(30));
    }
    if(showRead&&showProgress)place(FOCUS_PROGRESS,imax(unit(200),w-unit(145)),h-unit(29),unit(135),unit(24));
    int showNav=showRead&&!lookupOpen&&!focusMode;
    int navW=unit(55+54+56+55)+3*g,nx=(innerW-navW)/2,ny=h-bot+(unit(56)-bh)/2;
    if(showNav){place(PREV,nx,ny,unit(55),bh);nx+=unit(55)+g;place(PGEDIT,nx,ny+unit(4),unit(54),unit(28));nx+=unit(54)+g;
        place(GOTO,nx,ny,unit(56),bh);nx+=unit(56)+g;place(NEXT,nx,ny,unit(55),bh);}
    else{visible(PREV,0);visible(NEXT,0);visible(GOTO,0);visible(PGEDIT,0);}
    if(showNav&&innerW>unit(570))place(FOOT,m,ny+unit(9),imax(1,(innerW-navW)/2-2*m),unit(24));else visible(FOOT,0);
    hide_group(DISCUSS,CANCELWORD);
    if(showRead&&lookupOpen){
        int row=h-unit(47),wid=imin(w-2*m,unit(650)),left=(w-wid)/2;
        place(WORD,left,row,wid-unit(177),bh);place(SEARCHWORD,left+wid-unit(169),row,unit(93),bh);
        place(CANCELWORD,left+wid-unit(69),row,unit(69),bh);
    }else if(showRead&&!focusMode){
        int row=compact?h-unit(43):ny;
        int right=w-m;
        place(DEFINE,right-unit(88),row,unit(88),bh);
        place(DISCUSS,right-unit(250),row,unit(155),bh);
        EnableWindow(ctrl[DISCUSS],!loading&&(picture.pixels||(current.kind!=K_PDF&&layoutBook.count&&layoutBook.items[current.page].image<0)));
    }
    if(!hasBook&&!picker)place(INTRO_OPEN,(w-unit(152))/2,top+innerH/2+unit(47),unit(152),unit(42));
    if(picker==1){
        int pw=imin(w-2*m,unit(920)),px=(w-pw)/2,py=top+unit(9);
        place(LIB_HEAD,px,py,pw,unit(34));py+=unit(40);
        int bottom=h-unit(65),available=imax(unit(48),bottom-py-unit(6));
        int columns=pw>=unit(580)||available<unit(320)?7:5;
        int rows=(COVER_COUNT+columns-1)/columns;
        int cellH=imin(unit(225),available/rows),cellW=pw/columns;
        int deleteH=imin(unit(30),cellH/3),deleteW=imin(unit(72),cellW);
        for(int i=0;i<COVER_COUNT;i++)if(tiles[i].id){
            int x=px+(i%columns)*cellW,y=py+(i/columns)*cellH;
            place(COVER_FIRST+i,x,y,cellW,cellH-deleteH);
            place(REMOVE_FIRST+i,x+(cellW-deleteW)/2,y+cellH-deleteH,deleteW,deleteH);
        }
        place(LIB_BACK,px,bottom,unit(72),bh);
        place(LIB_GO,px+unit(79),bottom,unit(112),bh);
        {
            if(shelfCount>COVER_COUNT){
                place(LIB_PREVIOUS,px+pw-unit(160),bottom,unit(78),bh);
                place(LIB_NEXT,px+pw-unit(76),bottom,unit(76),bh);
            }
        }
    }else if(picker){
        int pw=imin(w-2*m,unit(660)),px=(w-pw)/2,py=top+unit(28);
        place(LIB_HEAD,px,py,pw,unit(38));py+=unit(48);
        place(LIB_LIST,px,py,pw,imax(unit(70),h-py-unit(86)));
        place(LIB_GO,px,h-unit(65),unit(114),unit(36));place(LIB_BACK,px+unit(123),h-unit(65),unit(85),unit(36));
    }
    InvalidateRect(mainWin,0,1);moving=0;
}
static W* pageFailure;
static void change_book_type(void){
    const W*name=current.kind==K_PDF?L"PDF":current.kind==K_EPUB?L"EPUB":L"TXT";
    WideBuf title={0};add_text(&title,current.title);add_text(&title,L"  ·  Book Nook");W*windowTitle=finish_text(&title);
    if(windowTitle){SetWindowTextW(mainWin,windowTitle);free(windowTitle);}
    SetWindowTextW(ctrl[FOOT],name);
}
static void show_page(void){
    if(!hasBook)return;
    ++seq;sliceStart=sliceEnd=sectionLength=previousSlice=0;loading=0;discard_picture();free(pageFailure);pageFailure=0;
    scrollX=scrollY=0;dragging=0;
    if(current.kind==K_PDF){
        loading=1;PdfJob*j=calloc(1,sizeof(*j));
        if(j){j->seq=seq;j->page=current.page;j->wantWidth=clampi(imax(unit(1400),readArea.r),1100,2050);j->path=dupw(current.file);pdf_request(j);}
        else{loading=0;pageFailure=dupw(L"The page could not be opened because memory is full.");}
    }else if(layoutBook.count){
        total=layoutBook.count;current.page=clampi(current.page,0,total-1);Leaf*page=&layoutBook.items[current.page];
        if(page->image<0){SetWindowTextW(ctrl[READER],page->text);restore_text_marks();SendMessageW(ctrl[READER],0x00b1,0,0);}
        else{Bytes image=unzip_at(layoutBook.zip,page->image);if(!decode_picture(image.bytes,image.size,&picture)){
                pageFailure=dupw(page->text&&*page->text?page->text:L"This illustration could not be displayed.");}
            free(image.bytes);paint_marks();}
    }
    layout();refresh_footer();idle_status();
    if(picture.pixels)scroll_bars(1);

    save_position(&current);
}
static void go_page(int page){
    if(!hasBook||total<=0)return;
    page=clampi(page,0,total-1);if(page==current.page){refresh_footer();return;}
    snapshot_offset();current.page=page;current.scroll=0;show_page();
}
static void turn_screen(int direction){
    if(!hasBook||loading)return;
    if((direction>0&&sliceEnd<sectionLength)||(direction<0&&sliceStart>0)){
        current.scroll=100000+(direction>0?sliceEnd:previousSlice);layout();save_position(&current);return;
    }
    int next=current.page+direction;
    if(next<0||next>=total)return;
    current.page=next;current.scroll=(direction<0&&current.kind!=K_PDF&&layoutBook.items[next].image<0)?199999:0;show_page();
}
static void toggle_focus(void){
    if(!hasBook)return;
    if(!focusMode){
        MonitorInfo mon={sizeof(mon)};
        if(!GetMonitorInfoW(MonitorFromWindow(mainWin,2),&mon))return;
        GetWindowRect(mainWin,&windowBeforeFocus);focusMode=1;lookupOpen=0;
        styleBeforeFocus=SetWindowLongPtrW(mainWin,-16,(I)0x96000000u);
        Rect r=mon.bounds;SetWindowPos(mainWin,0,r.l,r.t,r.r-r.l,r.b-r.t,0x34);
    }else{
        focusMode=0;SetWindowLongPtrW(mainWin,-16,styleBeforeFocus);Rect r=windowBeforeFocus;
        SetWindowPos(mainWin,0,r.l,r.t,r.r-r.l,r.b-r.t,0x34);
    }
    layout();SetFocus(mainWin);
}
static void accept_pdf(PdfResult*r){
    if(!r)return;
    if(!hasBook||current.kind!=K_PDF||r->seq!=seq){free_picture(&r->image);free(r);return;}
    loading=0;discard_picture();free(pageFailure);pageFailure=0;
    if(r->count>0){total=r->count;current.page=r->page;}
    if(r->error<0||!r->image.pixels){
        pageFailure=dupw((D)r->error==0x8007052bu||(D)r->error==0x80070056u?
            L"This PDF needs an unlocked copy before it can be read.":L"Windows could not render this PDF page.");
        if((D)r->error!=0x8007052bu&&(D)r->error!=0x80070056u){
            W detail[128]={0};_snwprintf(detail,127,L"Windows could not render this PDF page. Error 0x%08X.",(D)r->error);
            free(pageFailure);pageFailure=dupw(detail);
        }
    }else{picture=r->image;r->image.pixels=0;paint_marks();}
    free_picture(&r->image);free(r);refresh_footer();idle_status();layout();scroll_bars(1);save_position(&current);
}
static void open_id(int id){
    Record incoming={0};if(!stored_book(id,&incoming)){clear_record(&incoming);note(L"The book could not be found.");return;}
    Book prepared={0};W*error=0;
    if(incoming.kind!=K_PDF&&!open_text_book(incoming.file,incoming.kind==K_EPUB,&prepared,&error)){
        MessageBoxW(mainWin,error?error:L"This book could not be opened.",L"Book Nook",0x30);free(error);clear_record(&incoming);return;
    }
    if(GetFileAttributesW(incoming.file)==0xffffffff){MessageBoxW(mainWin,L"The saved book file is missing. Use Open book to select your original file.",L"Book Nook",0x30);free_book(&prepared);clear_record(&incoming);return;}
    flush();free_book(&layoutBook);clear_record(&current);current=incoming;lookupOpen=0;turned=orientation(current.id,-1);marking=0;SetWindowTextW(ctrl[HIGHLIGHT],L"Highlight");layoutBook=prepared;hasBook=1;picker=0;
    if(current.kind!=K_PDF){PdfJob*clear=calloc(1,sizeof(*clear));if(clear)pdf_request(clear);}
    total=current.kind==K_PDF?0:layoutBook.count;
    palette();fonts();change_book_type();show_page();didOpen=1;
}
static void open_path(const W*given){
    if(!given||!*given)return;
    D length=GetFullPathNameW(given,0,0,0);if(!length||length>32768)return;
    W*path=calloc((size_t)length+2,2);if(!path)return;
    if(!GetFullPathNameW(given,length+1,path,0)){free(path);return;}
    const W*ext=wcsrchr(path,'.');
    int kind=!ext?-1:!_wcsicmp(ext,L".pdf")?K_PDF:!_wcsicmp(ext,L".epub")?K_EPUB:!_wcsicmp(ext,L".txt")?K_TEXT:-1;
    if(kind<0){MessageBoxW(mainWin,L"Choose a PDF, EPUB or TXT book.",L"Book Nook",0x40);free(path);return;}
    int id=0;
    if(import_book(path,kind,&id))open_id(id);
    else MessageBoxW(mainWin,L"The file could not be added. Check that it is available on your laptop and that there is space to save it.",L"Book Nook",0x30);
    free(path);
}
static void choose_file(void){
    W*filename=calloc(32768,sizeof(W));if(!filename)return;
    static const W formats[]=L"Books (*.pdf; *.epub; *.txt)\0*.pdf;*.epub;*.txt\0PDF documents\0*.pdf\0EPUB books\0*.epub\0Plain text\0*.txt\0\0";
    OpenFile dialog={0};dialog.size=sizeof(dialog);dialog.owner=mainWin;dialog.filter=formats;dialog.index=1;
    dialog.file=filename;dialog.max=32768;dialog.title=L"Open a book";dialog.flags=0x8180cu;
    if(GetOpenFileNameW(&dialog))open_path(filename);free(filename);
}
static void list_row(int value,const W*name,void*unused){
    (void)unused;I i=SendMessageW(ctrl[LIB_LIST],0x180,0,(I)name);
    if(i>=0)SendMessageW(ctrl[LIB_LIST],0x19a,(U)i,value);
}
static void populate_list(int mode,int page){
    picker=mode;SendMessageW(ctrl[LIB_LIST],0x184,0,0);
    int n=mode==1?list_books(list_row,0):list_marks(current.id,list_row,0);
    SetWindowTextW(ctrl[LIB_HEAD],mode==1?(n?L"Your bookshelf":L"Your bookshelf is empty"):(n?L"Your bookmarks":L"No bookmarks in this book"));
    SetWindowTextW(ctrl[LIB_GO],mode==1?L"Add book":L"Go to page");
    EnableWindow(ctrl[LIB_GO],n>0||mode==1);if(n)SendMessageW(ctrl[LIB_LIST],0x186,0,0);
    if(mode==1){shelfCount=n;shelf_page(page);}
    layout();SetFocus(n?(mode==1?ctrl[COVER_FIRST]:ctrl[LIB_LIST]):ctrl[LIB_GO]);
}
static void choose_list(int mode){
    if(mode==2&&!hasBook)return;
    if(picker==mode){picker=0;layout();return;}
    flush();populate_list(mode,0);
}
static void activate_cover(int slot,int remove){
    if(picker!=1||slot<0||slot>=COVER_COUNT||!tiles[slot].id)return;
    int id=tiles[slot].id;
    if(!remove){open_id(id);return;}
    WideBuf prompt={0};add_text(&prompt,L"Delete “");add_text(&prompt,tiles[slot].title);
    add_text(&prompt,L"” from Book Nook?\r\n\r\nThis removes its bookshelf copy, highlights, bookmarks and reading progress. Your original file stays where it is.");
    W *question=finish_text(&prompt);if(!question)return;
    int confirmed=MessageBoxW(mainWin,question,L"Delete book",0x124)==6;
    free(question);if(!confirmed)return;
    if(!delete_book(id)){
        MessageBoxW(mainWin,L"Could not delete this book. Please try again.",L"Bookshelf",0x30);return;
    }
    if(hasBook&&current.id==id){
        ++seq;hasBook=loading=marking=turned=lookupOpen=total=0;
        cancel_paste();KillTimer(mainWin,2);
        PdfJob *clear=calloc(1,sizeof(*clear));if(clear)pdf_request(clear);
        discard_picture();free_book(&layoutBook);clear_record(&current);
        free(pageFailure);pageFailure=0;
        SetWindowTextW(ctrl[READER],L"");SetWindowTextW(mainWin,L"Book Nook");
        note(L"");palette();fonts();refresh_footer();
    }
    clean_deleted_files();SetTimer(mainWin,3,1400,0);
    populate_list(1,shelfPage);
}
static void list_select(void){
    int mode=picker;I pos=SendMessageW(ctrl[LIB_LIST],0x188,0,0);
    if(pos<0){if(mode==1)choose_file();return;}
    int value=(int)SendMessageW(ctrl[LIB_LIST],0x199,(U)pos,0);picker=0;
    if(mode==1)open_id(value);else{layout();go_page(value);}
}
static int pop(H menu,H anchor){
    Rect a;GetWindowRect(anchor,&a);int cmd=TrackPopupMenu(menu,0x0100|0x80,a.l,a.b+unit(3),0,mainWin,0);
    DestroyMenu(menu);return cmd;
}
static void toggle_mark(void){
    if(!hasBook||loading)return;
    if(!change_mark(current.id,current.page)){note(L"The bookmark could not be saved.");return;}
    refresh_footer();note(mark_present(current.id,current.page)?L"Page bookmarked":L"Bookmark removed");
}
static void mark_menu(void){
    if(!hasBook)return;H m=CreatePopupMenu();if(!m)return;
    AppendMenuW(m,loading?1:0,MARK_TOGGLE,mark_present(current.id,current.page)?L"Remove bookmark from this page":L"Bookmark this page");
    AppendMenuW(m,0,MARK_LIST,L"View bookmarks…");AppendMenuW(m,0,1080,L"Undo last highlight on this page");int cmd=pop(m,ctrl[MARKS]);
    if(cmd==MARK_TOGGLE)toggle_mark();else if(cmd==MARK_LIST)choose_list(2);else if(cmd==1080){undo_annotation(current.id,current.page);restore_text_marks();paint_marks();InvalidateRect(ctrl[CANVAS],0,0);}
}
static void style_change(int command){
    if(!hasBook||loading)return;snapshot_offset();
    int sizeChange=command==LOOK_SMALL||command==LOOK_BIG||command==LOOK_RESET;
    switch(command){
        case LOOK_SMALL:current.zoom=imax(60,current.zoom-10);break;
        case LOOK_BIG:current.zoom=imin(240,current.zoom+10);break;
        case LOOK_RESET:current.zoom=100;break;
        case LOOK_LIGHT:current.theme=0;break;
        case LOOK_PAPER:current.theme=1;break;
        case LOOK_NIGHT:current.theme=2;break;
        default:if(command<LOOK_WARM||command>LOOK_WARM+4)return;current.warmth=command-LOOK_WARM;
    }
    if(sizeChange&&picture.pixels){scroll_bars(1);}
    else if(sizeChange){fonts();layout();}
    else{palette();fonts();paint_marks();restore_text_marks();layout();if(picture.pixels)scroll_bars(1);}
    for(int id=OPEN;id<=LIB_HEAD;id++)if(ctrl[id])InvalidateRect(ctrl[id],0,1);
    save_position(&current);W out[64];_snwprintf(out,63,L"%ls  ·  %d%%",current.theme==2?L"Night":current.theme==1?L"Sepia":L"Light",current.zoom);note(out);
}
static void appearance(void){
    if(!hasBook)return;H m=CreatePopupMenu(),warm=CreatePopupMenu();if(!m||!warm)return;
    AppendMenuW(m,current.zoom>=240?1:0,LOOK_BIG,L"Larger    Ctrl +");AppendMenuW(m,current.zoom<=60?1:0,LOOK_SMALL,L"Smaller    Ctrl −");
    W line[64];_snwprintf(line,63,L"Reset size    (%d%%)",current.zoom);AppendMenuW(m,0,LOOK_RESET,line);
    AppendMenuW(m,0x800,0,0);AppendMenuW(m,current.theme==0?8:0,LOOK_LIGHT,L"Light");AppendMenuW(m,current.theme==1?8:0,LOOK_PAPER,L"Sepia");AppendMenuW(m,current.theme==2?8:0,LOOK_NIGHT,L"Night");
    const W*levels[]={L"Cool",L"Low",L"Medium",L"Warm",L"Warmest"};
    for(int i=0;i<5;i++)AppendMenuW(warm,current.warmth==i?8:0,(U)(LOOK_WARM+i),levels[i]);
    AppendMenuW(m,0x10,(U)warm,L"Page warmth");AppendMenuW(m,0x800,0,0);AppendMenuW(m,0,1090,L"Reading chat link…");int cmd=pop(m,ctrl[LOOK]);if(cmd==1090)link_chat(0);else if(cmd)style_change(cmd);
}
typedef struct {int leaf,offset;} ChapterTarget;
static int heading_line(const W *p,int n){
    const W *words[]={L"chapter",L"part",L"section",L"book",L"introduction",L"conclusion",L"epilogue",L"prologue"};
    if(n<1||n>120)return 0;
    if(*p=='#')return 1;
    for(int i=0;i<countof(words);i++){
        int j=0;
        while(j<n&&words[i][j]){
            W c=p[j];if(c>='A'&&c<='Z')c+=32;
            if(c!=words[i][j])break;j++;
        }
        if(!words[i][j]&&(j==n||p[j]==' '||p[j]==':'||p[j]=='\t'))return 1;
    }
    return 0;
}
static int index_entry(H menu,ChapterTarget **targets,int *count,int leaf,int offset,const W *label){
    if(*count>=60000)return 0;
    if((*count%32)==0){
        ChapterTarget *next=realloc(*targets,(*count+32)*sizeof(**targets));
        if(!next)return 0;*targets=next;
    }
    if(!AppendMenuW(menu,0,*count+1,label))return 0;
    (*targets)[(*count)++]=(ChapterTarget){leaf,offset};return 1;
}
static void chapter_index(void){
    H menu=CreatePopupMenu();if(!menu)return;
    ChapterTarget *targets=0;int count=0;const W *last=L"";
    for(int i=0;i<layoutBook.count;i++){
        Leaf *leaf=&layoutBook.items[i];const W *name=leaf->title;
        if(name&&*name&&_wcsicmp(name,last)){
            if(!index_entry(menu,&targets,&count,i,0,name))break;
            last=name;
        }
        if(current.kind!=K_TEXT||!leaf->text)continue;
        const W *p=leaf->text;int offset=0;
        while(*p){
            int n=0;while(p[n]&&p[n]!='\r'&&p[n]!='\n')n++;
            if(heading_line(p,n)){
                W line[121];memcpy(line,p,n*sizeof(W));line[n]=0;
                if(!index_entry(menu,&targets,&count,i,offset,line))break;
            }
            p+=n;offset+=n;if(*p=='\r'&&p[1]=='\n')p++;
            if(*p){p++;offset++;}
        }
    }
    if(!count){
        for(int i=0;i<total;i+=imax(1,(total+39)/40)){
            W label[40];_snwprintf(label,39,L"Page %d",i+1);
            if(!index_entry(menu,&targets,&count,i,0,label))break;
        }
    }
    int chosen=pop(menu,ctrl[INDEX_BUTTON]);
    if(chosen>0&&chosen<=count){
        ChapterTarget target=targets[chosen-1];current.page=target.leaf;
        current.scroll=target.offset?100000+target.offset:0;show_page();
    }
    free(targets);
}
static void enter_page(void){
    W buf[24]={0};GetWindowTextW(ctrl[PGEDIT],buf,23);int n=0;
    for(int i=0;buf[i];i++){if(buf[i]<'0'||buf[i]>'9'){refresh_footer();return;}if(n<10000000)n=n*10+buf[i]-'0';}
    if(n>0)go_page(n-1);else refresh_footer();SetFocus(current.kind==K_PDF?ctrl[CANVAS]:ctrl[READER]);
}
static void paint_button(DrawItem*d){
    int id=(int)d->ctlId,disabled=(d->state&4)!=0,pressed=(d->state&1)!=0;
    int primary=id==INTRO_OPEN||id==OPEN||id==LIB_GO;
    D fill=primary?accent:panel,fg=primary?(current.theme==2?rgb(20,40,31):rgb(255,255,247)):ink;
    if(disabled){fill=panel;fg=muted;}if(pressed){fill=edgeColor;fg=ink;}
    Rect r=d->rc;rectfill(d->dc,r,bg);
    H brush=CreateSolidBrush(fill),pen=CreatePen(0,1,primary?fill:edgeColor),oldB=SelectObject(d->dc,brush),oldP=SelectObject(d->dc,pen);
    RoundRect(d->dc,r.l,r.t,r.r,r.b,unit(12),unit(12));SelectObject(d->dc,oldP);SelectObject(d->dc,oldB);DeleteObject(pen);DeleteObject(brush);
    W name[100];GetWindowTextW(d->hwnd,name,100);H prev=SelectObject(d->dc,fontUI);SetBkMode(d->dc,1);SetTextColor(d->dc,fg);
    DrawTextW(d->dc,name,-1,&r,1|4|0x20|0x800);SelectObject(d->dc,prev);
    if(d->state&0x10){r.l+=3;r.t+=3;r.r-=3;r.b-=3;DrawFocusRect(d->dc,&r);}
}
static void paint_main(void){
    Paint ps;H dc=BeginPaint(mainWin,&ps);Rect r;GetClientRect(mainWin,&r);FillRect(dc,&r,brushBg);
    if(picker==1){Rect shelf={0,unit(66),r.r,r.b};rectfill(dc,shelf,shelf_background());}
    Rect line={0,unit(65),r.r,unit(66)};rectfill(dc,line,edgeColor);
    if(!hasBook&&!picker){
        int center=(readArea.t+readArea.b)/2;
        if(!readArea.b)center=r.b/2;
        Rect title={unit(14),center-unit(77),r.r-unit(14),center+unit(3)};
        H display=font(38,400,L"Georgia"),before=SelectObject(dc,display);SetBkMode(dc,1);SetTextColor(dc,ink);
        DrawTextW(dc,L"Open your first book",-1,&title,1|4|0x20|0x800);
        SelectObject(dc,fontBody);SetTextColor(dc,muted);Rect sub={0,center+unit(1),r.r,center+unit(33)};
        DrawTextW(dc,L"PDF, EPUB or plain text",-1,&sub,1|4|0x20|0x800);
        SelectObject(dc,before);DeleteObject(display);
    }
    EndPaint(mainWin,&ps);
}
static void canvas_paint(H hwnd){
    Paint ps;H dc=BeginPaint(hwnd,&ps);Rect r;GetClientRect(hwnd,&r);FillRect(dc,&r,brushBg);
    if(picture.pixels&&scaledWidth>0&&scaledHeight>0){
        DibHead dib={sizeof(dib),rasterW,-rasterH,1,32,0,0,0,0,0,0};
        SetStretchBltMode(dc,4);SetBrushOrgEx(dc,0,0,0);
        StretchDIBits(dc,padX,padY,scaledWidth,scaledHeight,0,0,rasterW,rasterH,tinted?tinted:picture.pixels,&dib,0,0x00cc0020);
    }else{H f=SelectObject(dc,fontBody);SetTextColor(dc,muted);SetBkMode(dc,1);
        const W*notice=loading?L"Opening page…":pageFailure?pageFailure:L"";
        DrawTextW(dc,notice,-1,&r,1|4|0x20|0x800|0x8000);SelectObject(dc,f);}
    if(markDrag){Rect box={imin(markFrom.x,markTo.x),imin(markFrom.y,markTo.y),imax(markFrom.x,markTo.x)+1,imax(markFrom.y,markTo.y)+1};DrawFocusRect(dc,&box);}
    EndPaint(hwnd,&ps);
}
static void scroll_view(int bar,int delta){
    int *value=bar?&scrollY:&scrollX;Rect r;GetClientRect(ctrl[CANVAS],&r);int cap=bar?scaledHeight-r.b:scaledWidth-r.r;
    *value=clampi(*value+delta,0,imax(0,cap));scroll_bars(0);
    if(!loading)SetTimer(mainWin,2,400,0);
}
static I canvas_proc(H h,D msg,U w,I l){
    switch(msg){
        case 0x000f:canvas_paint(h);return 0;
        case 0x0014:return 1;
        case 0x0201:if(marking&&picture.pixels){markDrag=1;markFrom=markTo=(Point){(short)LOW(l),(short)HIGH(l)};SetCapture(h);return 0;}SetFocus(h);dragging=1;dragStart=(Point){(short)LOW(l),(short)HIGH(l)};dragEnd=(Point){scrollX,scrollY};SetCapture(h);return 0;
        case 0x0200:if(markDrag){markTo=(Point){(short)LOW(l),(short)HIGH(l)};InvalidateRect(h,0,0);return 0;}if(dragging){scrollX=dragEnd.x+dragStart.x-(short)LOW(l);scrollY=dragEnd.y+dragStart.y-(short)HIGH(l);scroll_bars(0);SetTimer(mainWin,2,400,0);}return 0;
        case 0x0202:if(markDrag){markDrag=0;ReleaseCapture();Point a=norm_point(markFrom),b=norm_point((Point){(short)LOW(l),(short)HIGH(l)});
            int x=imin(a.x,b.x),y=imin(a.y,b.y),r=imax(a.x,b.x),bottom=imax(a.y,b.y);
            if(turned&&r-x<50){x=imax(0,x-42);r=imin(10000,r+42);}else if(bottom-y<50){y=imax(0,y-42);bottom=imin(10000,bottom+42);}
            if(r>x&&bottom>y){annotation(current.id,current.page,1,x,y,r,bottom);paint_marks();}InvalidateRect(h,0,0);return 0;}if(dragging){dragging=0;ReleaseCapture();}return 0;
        case 0x0215:dragging=0;return 0;
        case 0x020a:{
            int wheel=(short)HIGH(w),dir=wheel>0?-1:1;
            if(GetKeyState(0x11)<0){style_change(dir<0?LOOK_BIG:LOOK_SMALL);return 0;}
            Rect r;GetClientRect(h,&r);int maxY=imax(0,scaledHeight-r.b);
            if((dir<0&&scrollY>0)||(dir>0&&scrollY<maxY))scroll_view(1,-wheel*unit(54)/120);
            else if(!loading&&wheel)turn_screen(dir);return 0;
        }
        case 0x0114:case 0x0115:{
            int b=msg==0x115;ScrollInfo info={sizeof(info),0x17,0,0,0,0,0};GetScrollInfo(h,b,&info);int delta=0;
            switch(LOW(w)){case 0:delta=-unit(30);break;case 1:delta=unit(30);break;case 2:delta=-(int)info.page;break;case 3:delta=(int)info.page;break;
                case 4:case 5:delta=info.track-info.pos;break;case 6:delta=-info.pos;break;case 7:delta=info.max-info.pos;break;default:return 0;}
            scroll_view(b,delta);return 0;
        }
    }
    return DefWindowProcW(h,msg,w,l);
}
static I edit_reader_proc(H h,D msg,U w,I l){
    if(msg==0x020a&&hasBook&&GetKeyState(0x11)>=0){turn_screen((short)HIGH(w)>0?-1:1);return 0;}
    if(msg==0x007b){
        H menu=CreatePopupMenu();if(!menu)return 0;
        AppendMenuW(menu,0,1,L"Copy");
        Point p={(short)LOW(l),(short)HIGH(l)};if(l==-1)GetCursorPos(&p);
        int action=TrackPopupMenu(menu,0x102,p.x,p.y,0,mainWin,0);DestroyMenu(menu);
        if(action==1)SendMessageW(mainWin,WM_COMMAND,COPY_BUTTON,0);
        return 0;
    }
    I result=CallWindowProcW(oldReader,h,msg,w,l);
    if(msg==0x0202&&marking){D a=0,b=0;SendMessageW(h,0xb0,(U)&a,(I)&b);if(a<b&&annotation(current.id,current.page,0,a+sliceStart,b+sliceStart,0,0)){text_mark(a+sliceStart,b+sliceStart,0,0,0);SendMessageW(h,0xb1,b,b);}}
    if(msg==0x020a||msg==0x0115||msg==0x0101){if(hasBook&&!moving)SetTimer(mainWin,2,400,0);}
    return result;
}
static I shelf_proc(H,D,U,I);
static WndProc originalShelf;
static void link_chat(int shareAfter){
    W*saved=reading_chat();shareAfterLink=shareAfter;lookupOpen=2;cancel_paste();
    SendMessageW(ctrl[WORD],0xc5,1024,0);SendMessageW(ctrl[WORD],0x1501,1,(I)L"Paste your ChatGPT project or conversation link");
    SetWindowTextW(ctrl[WORD],saved?saved:L"");free(saved);SetWindowTextW(ctrl[SEARCHWORD],L"Save link");
    layout();SetFocus(ctrl[WORD]);SendMessageW(ctrl[WORD],0xb1,0,-1);
}
static void copy_reading_page(void){
    if(!hasBook||loading)return;
    if(picture.pixels){
        if(share_page(mainWin,0,&picture,0))note(L"Page image copied");
        else MessageBoxW(mainWin,L"Could not copy the page image. Try again.",L"Copy page",0x40);
        return;
    }
    D a=0,b=0;H reader=ctrl[READER];SendMessageW(reader,0xb0,(U)&a,(I)&b);
    if(a==b)SendMessageW(reader,0xb1,0,-1);
    SendMessageW(reader,0x301,0,0);
    if(a==b)SendMessageW(reader,0xb1,a,b);
    note(a==b?L"Page copied":L"Selection copied");
}
static void discuss_page(void){
    if(!hasBook||loading)return;
    W *shown=0;const W*text=0;
    if(current.kind!=K_PDF&&layoutBook.count&&layoutBook.items[current.page].image<0)text=shown=edit_string(ctrl[READER]);
    W*stored=reading_chat();W*target=chat_link(stored);free(stored);
    if(!target){free(shown);link_chat(1);return;}
    int result=share_page(mainWin,text,picture.pixels?&picture:0,target);free(shown);free(target);
    if(result==2)note(L"Opening linked ChatGPT conversation…");
    else MessageBoxW(mainWin,result?L"Page copied. Open ChatGPT and press Ctrl+V in the message box.":L"The page could not be copied. Try again once the page is visible.",L"Discuss page",0x40);
}
static void open_google(void){
    cancel_paste();
    if((I)ShellExecuteW(mainWin,L"open",L"chrome.exe",L"https://www.google.com/",0,1)<=32)
        MessageBoxW(mainWin,L"Book Nook could not open Google Chrome. Check that Chrome is installed.",L"Google",0x40);
}
static void search_word(void){
    if(lookupOpen!=2)return;
    W*entry=edit_string(ctrl[WORD]);W*url=chat_link(entry);free(entry);
    if(!url){MessageBoxW(mainWin,L"Open your project or a conversation inside it, then copy the browser address.",L"Reading chat link",0x40);return;}
    int saved=save_reading_chat(url);free(url);
    if(!saved){MessageBoxW(mainWin,L"The link could not be saved.",L"Book Nook",0x30);return;}
    lookupOpen=0;layout();note(L"Reading chat linked");
    if(shareAfterLink)discuss_page();
    else MessageBoxW(mainWin,L"Reading chat saved. Use Discuss in ChatGPT to open it with the current page.",L"Book Nook",0x40);
}
static void on_create(H hwnd){
    mainWin=hwnd;D queried=GetDpiForWindow(hwnd);if(queried)dpi=(int)queried;palette();
    button(DISCUSS,L"Discuss in ChatGPT");button(DEFINE,L"Google");
    input(WORD,0,0);SendMessageW(ctrl[WORD],0xc5,100,0);SendMessageW(ctrl[WORD],0x1501,1,(I)L"Type or paste a word");
    button(SEARCHWORD,L"Search");button(CANCELWORD,L"Cancel");button(ROTATE,L"Rotate");button(HIGHLIGHT,L"Highlight");button(OPEN,L"Open book");button(SHELF,L"Bookshelf");button(LOOK,L"Aa");button(MARKS,L"☆ Bookmarks");
    button(COPY_BUTTON,L"Copy");label(FOCUS_PROGRESS,L"");button(INDEX_BUTTON,L"☰");button(FOCUS_BUTTON,L"Focus");button(PREV,L"←");button(NEXT,L"→");button(GOTO,L"Go");input(PGEDIT,0,0);
    label(FOOT,L"");label(BRAND,L"Book Nook");label(TITLE,L"");button(INTRO_OPEN,L"Choose a book");
    input(READER,1,1);oldReader=(WndProc)SetWindowLongPtrW(ctrl[READER],-4,(I)edit_reader_proc);
    control(CANVAS,L"BookNookCanvas",L"Book page",TABSTOP|VSCROLL|HSCROLL,0);
    control(LIB_LIST,L"LISTBOX",L"Books",TABSTOP|VSCROLL|0x1u|0x100u|0x80u,0x200u);
    originalShelf=(WndProc)SetWindowLongPtrW(ctrl[LIB_LIST],-4,(I)shelf_proc);SendMessageW(ctrl[LIB_LIST],0x1a0,0,unit(38));button(LIB_GO,L"Read book");button(LIB_BACK,L"Back");label(LIB_HEAD,L"Your bookshelf");
    button(LIB_PREVIOUS,L"Previous");button(LIB_NEXT,L"Next");
    for(int i=0;i<COVER_COUNT;i++){button(COVER_FIRST+i,L"Book");button(REMOVE_FIRST+i,L"Delete");}
    fonts();
    for(int id=OPEN;id<=LIB_HEAD;id++)if(!ctrl[id]){MessageBoxW(hwnd,L"Windows could not create the reading controls.",L"Book Nook",0x10);PostMessageW(hwnd,0x10,0,0);return;}
    ready=1;pdf_start(hwnd);DragAcceptFiles(hwnd,1);layout();
}
static int keyboard(Msg*m){
    if(m->msg!=0x100)return 0;int key=(int)m->w,controlKey=GetKeyState(0x11)<0,shift=GetKeyState(0x10)<0;
    if(focusMode&&key==27){toggle_focus();return 1;}
    if(controlKey&&key=='C'&&GetFocus()!=ctrl[WORD]&&GetFocus()!=ctrl[PGEDIT]&&hasBook&&!picker){copy_reading_page();return 1;}
    if(lookupOpen&&GetFocus()==ctrl[WORD]){
        if(key==13){search_word();return 1;}if(key==27){lookupOpen=0;layout();return 1;}return 0;
    }
    if(focusMode&&controlKey&&key!='C'&&key!='A'&&key!='0'&&key!=0xbb&&key!=0xbd&&key!=0x6b&&key!=0x6d)return 1;
    if(controlKey){
        switch(key){
            case 'O':choose_file();return 1;
            case 'L':choose_list(1);return 1;
            case 'D':toggle_mark();return 1;
            case 0xbb:case 0x6b:style_change(LOOK_BIG);return 1;
            case 0xbd:case 0x6d:style_change(LOOK_SMALL);return 1;
            case '0':style_change(LOOK_RESET);return 1;
        }
        return 0;
    }
    if(key==27&&picker){picker=0;layout();return 1;}
    if(picker==1){
        H focus=GetFocus();
        for(int i=0;i<COVER_COUNT;i++)if(focus==ctrl[COVER_FIRST+i]&&key==13){activate_cover(i,0);return 1;}
        return 0;
    }
    if(picker){if(key==13&&GetFocus()==ctrl[LIB_LIST]){list_select();return 1;}return 0;}
    if(!hasBook)return 0;
    if(GetFocus()==ctrl[PGEDIT]){if(key==13){enter_page();return 1;}return 0;}
    if(shift)return 0;
    if(key==0x21||key==0x25){turn_screen(-1);return 1;}
    if(key==0x22||key==0x27){turn_screen(1);return 1;}
    if(m->hwnd==ctrl[CANVAS]){
        if(key==0x26||key==0x28){scroll_view(1,key==0x26?-unit(48):unit(48));return 1;}
        if(key==0x24||key==0x23){go_page(key==0x24?0:total-1);return 1;}
    }
    return 0;
}
static I shelf_proc(H h,D msg,U w,I l);
static WndProc originalShelf;
static I shelf_proc(H h,D msg,U w,I l){
    I result=CallWindowProcW(originalShelf,h,msg,w,l);
    if(msg==0x202&&picker){I hit=SendMessageW(h,0x1a9,0,l);if(!HIGH(hit)){SendMessageW(h,0x186,LOW(hit),0);list_select();}}
    return result;
}
static I main_proc(H h,D msg,U w,I l){
    switch(msg){
        case 1:on_create(h);return 0;
        case 5:layout();return 0;
        case 0x0024:{MinMax*limits=(MinMax*)l;limits->minTrack=(Point){unit(480),unit(370)};return 0;}
        case 0x02e0:{
            int next=LOW(w);if(next)dpi=next;Rect*requested=(Rect*)l;
            SetWindowPos(h,0,requested->l,requested->t,requested->r-requested->l,requested->b-requested->t,0x0014);
            if(ready){fonts();layout();}return 0;
        }
        case 0x000f:paint_main();return 0;
        case 0x0014:return 1;
        case 0x002b:{
            DrawItem *item=(DrawItem*)l;
            if(item->ctlId>=COVER_FIRST&&item->ctlId<COVER_FIRST+COVER_COUNT)paint_cover(item);
            else paint_button(item);
            return 1;
        }
        case 0x0133:case 0x0134:case 0x0138:{
            H dc=(H)w,c=(H)l;int reading=c==ctrl[READER],editing=c==ctrl[PGEDIT]||c==ctrl[LIB_LIST];
            D back=reading?paper:editing?panel:bg;SetBkColor(dc,back);
            if(picker==1&&c==ctrl[LIB_HEAD]){SetBkMode(dc,1);SetTextColor(dc,current.theme==2?rgb(250,231,211):rgb(54,40,36));return (I)GetStockObject(5);}
            SetTextColor(dc,c==ctrl[FOOT]||c==ctrl[TITLE]?muted:ink);
            return (I)(reading?brushPaper:editing?brushPanel:brushBg);
        }
        case WM_COMMAND:{
            int id=LOW(w),evt=HIGH(w);if(id==LIB_LIST&&evt==2){list_select();return 0;}
            if(evt)return 0;
            if(id>=REMOVE_FIRST&&id<REMOVE_FIRST+COVER_COUNT){activate_cover(id-REMOVE_FIRST,1);return 0;}
            if(id>=COVER_FIRST&&id<COVER_FIRST+COVER_COUNT){activate_cover(id-COVER_FIRST,0);return 0;}
            switch(id){
                case OPEN:case INTRO_OPEN:choose_file();break;
                case COPY_BUTTON:copy_reading_page();break;
                case FOCUS_BUTTON:toggle_focus();break;
                case INDEX_BUTTON:chapter_index();break;
                case SHELF:choose_list(1);break;
                case DISCUSS:discuss_page();break;case DEFINE:open_google();break;
                case SEARCHWORD:search_word();break;case CANCELWORD:lookupOpen=0;layout();break;
                case LOOK:appearance();break;
                case ROTATE:turned=!turned;orientation(current.id,turned);paint_marks();layout();scroll_bars(1);break;
                case HIGHLIGHT:{
                    D a=0,b=0;SendMessageW(ctrl[READER],0xb0,(U)&a,(I)&b);
                    if(!picture.pixels&&current.kind!=K_PDF&&a<b){if(annotation(current.id,current.page,0,a+sliceStart,b+sliceStart,0,0)){restore_text_marks();SendMessageW(ctrl[READER],0xb1,b,b);}break;}
                    marking=!marking;SetWindowTextW(ctrl[HIGHLIGHT],marking?L"✓ Highlight":L"Highlight");note(marking?L"Drag across a line":L"");break;
                }
                case MARKS:mark_menu();break;
                case PREV:turn_screen(-1);break;
                case NEXT:turn_screen(1);break;
                case GOTO:enter_page();break;
                case LIB_GO:if(picker==1)choose_file();else list_select();break;

                case LIB_PREVIOUS:case LIB_NEXT:shelf_page(shelfPage+(id==LIB_NEXT?1:-1));layout();SetFocus(ctrl[COVER_FIRST]);break;
                case LIB_BACK:picker=0;layout();break;
            }
            return 0;
        }
        case 0x0233:{H drop=(H)w;D n=DragQueryFileW(drop,0,0,0);W*file=calloc((size_t)n+2,2);
            if(n&&file){DragQueryFileW(drop,0,file,n+1);open_path(file);}free(file);DragFinish(drop);return 0;}
        case COVER_DONE:accept_cover((CoverJob*)l);return 0;
        case PDF_DONE:accept_pdf((PdfResult*)l);return 0;
        case SHARE_RESULT:
            if(w)note(L"Paste sent to ChatGPT");
            else if(l)note(L"Page copied. Paste into ChatGPT with Ctrl+V.");
            else note(L"Clipboard changed before pasting. Click Discuss in ChatGPT again.");
            return 0;
        case WM_APP+7:{
            int id=last_book();if(startupPath){open_path(startupPath);free(startupPath);startupPath=0;}
            if(!didOpen&&id)choose_list(1);return 0;
        }
        case 0x0113:if(w==4){KillTimer(h,4);showProgress=0;visible(FOCUS_PROGRESS,0);return 0;}if(w==3){KillTimer(h,3);clean_deleted_files();return 0;}if(w==2){KillTimer(h,2);if(hasBook&&!loading)flush();}return 0;
        case 0x0010:cancel_paste();flush();DestroyWindow(h);return 0;
        case 2:ready=0;PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
static int register_class(const W*name,WndProc fn,int canvas){
    WClass c={0};c.size=sizeof(c);c.style=3;c.proc=fn;c.inst=instance;
    c.icon=LoadIconW(instance,RID(1));c.smallIcon=c.icon;c.cursor=LoadCursorW(0,RID(canvas?32649:32512));
    c.name=name;return RegisterClassExW(&c)!=0;
}
/* Windows promotes primary touchscreen taps to mouse messages. Handle the pair
   before dispatch so the same gesture works on text, images and page margins. */
static int reading_tap(const Msg *m){
    static int held,zone,priorZone,book,page,focus,suppress;
    static int nativeTouch;
    static D pointerId;
    static Point start,prior;
    static uint64_t downAt,lastUp;
    int pointer=m->msg>=0x245&&m->msg<=0x247;
    int down=m->msg==0x201||m->msg==0x203||m->msg==0x246;
    int up=m->msg==0x202||m->msg==0x247;
    if(!down&&!up&&m->msg!=0x200&&!pointer)return 0;
    if(pointer){
        D id=LOW(m->w),type=0;
        if(down){
            if(!GetPointerType(id,&type)||type!=2)return 0;
            nativeTouch=1;pointerId=id;
        }else if(id!=pointerId)return 0;
        if(up)pointerId=0;
    }else{
        if(nativeTouch)return 0;
        if(((U)GetMessageExtraInfo()&0xffffff80u)!=0xff515780u){
            if(down||up)held=priorZone=suppress=0;
            return 0;
        }
    }
    if(!hasBook||picker||lookupOpen||
       (m->hwnd!=mainWin&&m->hwnd!=ctrl[READER]&&m->hwnd!=ctrl[CANVAS]&&m->hwnd!=ctrl[FOCUS_PROGRESS])){
        if(down||up){held=0;priorZone=0;suppress=0;}return 0;
    }
    Point p=pointer?(Point){(short)LOW(m->l),(short)HIGH(m->l)}:m->point;
    Point origin={0};ClientToScreen(mainWin,&origin);
    int imagePage=current.kind==K_PDF||picture.pixels;
    H view=ctrl[imagePage?CANVAS:READER];
    Point pageOrigin={0};ClientToScreen(view,&pageOrigin);
    Rect viewport={0};GetClientRect(view,&viewport);
    Rect pageBounds=viewport;
    if(picture.pixels){
        pageBounds.l=imax(viewport.l,bookPage.l);pageBounds.r=imin(viewport.r,bookPage.r);
        pageBounds.t=imax(viewport.t,bookPage.t);pageBounds.b=imin(viewport.b,bookPage.b);
    }
    int x=p.x-pageOrigin.x,y=p.y-pageOrigin.y;
    int width=pageBounds.r-pageBounds.l,height=pageBounds.b-pageBounds.t;
    int region=0;
    if(width>0&&height>0&&p.x>=origin.x&&p.x<origin.x+readArea.r&&
       y>=pageBounds.t&&y<imin(viewport.b,pageBounds.b+unit(16))){
        if(focusMode&&x>=pageBounds.l-unit(14)&&x<pageBounds.r+unit(14)&&
           y>=pageBounds.b-imin(unit(68),height/4))region=3;
        else if(x<pageBounds.l+width/3)region=1;
        else if(x>=pageBounds.r-width/3)region=2;
        else region=4;
    }
    if(marking&&region!=3){held=priorZone=suppress=0;return 0;}
    uint64_t now=GetTickCount64();
    if(down){
        suppress=0;held=region!=0;zone=region;start=p;downAt=now;
        if(held&&region!=4&&priorZone==region&&now-lastUp<=650&&book==current.id&&page==current.page&&focus==focusMode&&
           (region==3||(p.x>=prior.x-unit(30)&&p.x<=prior.x+unit(30)&&p.y>=prior.y-unit(30)&&p.y<=prior.y+unit(30)))){
            /* Defer the action until release so a second press can still become a drag. */
            suppress=1;
        }else priorZone=0;
        return pointer?0:suppress;
    }
    if(held&&(p.x<start.x-unit(16)||p.x>start.x+unit(16)||p.y<start.y-unit(16)||p.y>start.y+unit(16))){
        held=priorZone=suppress=0;return 0;
    }
    if(up&&suppress){
        suppress=held=priorZone=0;
        if(region==zone&&now-downAt<=450){
            if(pointer)ReleaseCapture();
            if(zone==3)toggle_focus();else turn_screen(zone==1?-1:1);
        }
        return 1;
    }
    if(up&&held){
        held=0;if(region!=zone||now-downAt>450){priorZone=0;return 0;}
        if(total>0){
            W progress[48];_snwprintf(progress,47,L"Page %d of %d",current.page+1,total);
            SetWindowTextW(ctrl[FOCUS_PROGRESS],progress);showProgress=1;
            Rect window;GetClientRect(mainWin,&window);
            place(FOCUS_PROGRESS,imax(unit(200),window.r-unit(145)),window.b-unit(29),unit(135),unit(24));
            SetTimer(mainWin,4,2400,0);
        }
        lastUp=now;prior=p;priorZone=zone;book=current.id;page=current.page;focus=focusMode;
    }
    return 0;
}
void book_nook_start(void){
    instance=GetModuleHandleW(0);LoadLibraryExW(L"msftedit.dll",0,0x800);HR init=CoInitializeEx(0,2);
    GdiInput start={1,0,0,0};if(GdiplusStartup(&gdiToken,&start,0)!=0){MessageBoxW(0,L"Windows graphics could not start.",L"Book Nook",0x10);ExitProcess(1);}
    if(!store_open()){MessageBoxW(0,L"Book Nook could not open your reading shelf. Check that your Windows account can save files in its local app folder.",L"Book Nook",0x10);ExitProcess(1);}
    if(!register_class(L"BookNookDesktopWindow",main_proc,0)||!register_class(L"BookNookCanvas",canvas_proc,1)){MessageBoxW(0,L"The reading window could not be created.",L"Book Nook",0x10);ExitProcess(1);}
    int argc=0;W**argv=CommandLineToArgvW(GetCommandLineW(),&argc);if(argv&&argc>1)startupPath=dupw(argv[1]);if(argv)LocalFree(argv);
    Rect area={0,0,1280,800};SystemParametersInfoW(0x0030,0,&area,0);
    H dc=GetDC(0);if(dc){dpi=imax(96,GetDeviceCaps(dc,88));ReleaseDC(0,dc);}
    int width=imin(area.r-area.l,unit(1190)),height=imin(area.b-area.t,unit(848));
    width=imax(380,width-unit(20));height=imax(320,height-unit(14));
    H window=CreateWindowExW(0x00010000,L"BookNookDesktopWindow",L"Book Nook",0x02cf0000u,
        area.l+(area.r-area.l-width)/2,area.t+(area.b-area.t-height)/2,width,height,0,0,instance,0);
    if(!window){MessageBoxW(0,L"Book Nook could not start its window.",L"Book Nook",0x10);ExitProcess(1);}
    ShowWindow(window,5);UpdateWindow(window);PostMessageW(window,WM_APP+7,0,0);
    Msg messageInLoop;
    while(GetMessageW(&messageInLoop,0,0,0)>0){
        if(reading_tap(&messageInLoop)||keyboard(&messageInLoop))continue;
        if(messageInLoop.msg==0x100&&messageInLoop.w==9&&IsDialogMessageW(window,&messageInLoop))continue;
        TranslateMessage(&messageInLoop);DispatchMessageW(&messageInLoop);
    }
    pdf_stop();if(coverThread){WaitForSingleObject(coverThread,0xffffffff);CloseHandle(coverThread);}clear_tiles();discard_picture();free_book(&layoutBook);clear_record(&current);store_close();free(message);free(pageFailure);
    if(gdiToken)GdiplusShutdown(gdiToken);if(init>=0)CoUninitialize();ExitProcess(0);
}
