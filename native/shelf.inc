/* Shelf cover controls retain native button focus, keyboard and screen-reader support. */
enum { COVER_FIRST=180, COVER_COUNT=14, REMOVE_FIRST=200, COVER_DONE=WM_APP+22 };
typedef struct {int id,attempted; W *title; Picture image;} CoverTile;
typedef struct {int id,kind; W *path; Picture image;} CoverJob;
static CoverTile tiles[COVER_COUNT];
static int shelfPage,shelfCount;
static H coverThread;

static void clear_tiles(void){
    for(int i=0;i<COVER_COUNT;i++){
        free(tiles[i].title);free_picture(&tiles[i].image);
        tiles[i]=(CoverTile){0};
    }
}
static void sample_cover(Picture *p){
    if(!p->pixels||(p->w<=224&&p->h<=300))return;
    int w=imin(224,imax(1,p->w*300/p->h)),h=imax(1,p->h*w/p->w);
    h=imin(h,300);
    D *small=malloc((size_t)w*h*sizeof(D));
    if(!small){free_picture(p);return;}
    for(int y=0;y<h;y++)for(int x=0;x<w;x++)
        small[y*w+x]=p->pixels[(y*p->h/h)*p->w+x*p->w/w];
    free_picture(p);*p=(Picture){w,h,small};
}
static D cover_worker(H arg){
    CoverJob *job=arg;
    HR initialized=RoInitialize(1);
    if(initialized>=0){
        if(job->kind==K_PDF)pdf_cover(job->path,&job->image);
        else epub_cover(job->path,&job->image);
        sample_cover(&job->image);RoUninitialize();
    }
    free(job->path);
    if(!PostMessageW(mainWin,COVER_DONE,0,(I)job)){free_picture(&job->image);free(job);}
    return 0;
}
static void next_cover(void){
    if(coverThread||picker!=1)return;
    for(int i=0;i<COVER_COUNT;i++){
        CoverTile *tile=&tiles[i];
        if(!tile->id||tile->attempted)continue;
        tile->attempted=1;
        Record r={0};
        if(stored_book(tile->id,&r)&&r.kind!=K_TEXT){
            CoverJob *job=calloc(1,sizeof(*job));
            if(job){
                job->id=r.id;job->kind=r.kind;job->path=r.file;r.file=0;
                coverThread=CreateThread(0,0,cover_worker,job,0,0);
                if(!coverThread){free(job->path);free(job);}
            }
        }
        clear_record(&r);
        if(coverThread)return;
    }
}
static void accept_cover(CoverJob *job){
    CloseHandle(coverThread);coverThread=0;
    for(int i=0;i<COVER_COUNT;i++)if(tiles[i].id==job->id){
        free_picture(&tiles[i].image);tiles[i].image=job->image;job->image.pixels=0;
        InvalidateRect(ctrl[COVER_FIRST+i],0,0);break;
    }
    free_picture(&job->image);free(job);next_cover();
}
static void shelf_page(int page){
    clear_tiles();
    shelfPage=clampi(page,0,imax(0,(shelfCount-1)/COVER_COUNT));
    for(int i=0;i<COVER_COUNT&&shelfPage*COVER_COUNT+i<shelfCount;i++){
        int id=(int)SendMessageW(ctrl[LIB_LIST],0x199,(U)(shelfPage*COVER_COUNT+i),0);
        Record r={0};
        if(stored_book(id,&r)){
            tiles[i].id=id;tiles[i].title=r.title;r.title=0;
            W *extension=wcsrchr(tiles[i].title,'.');
            if(extension&&extension!=tiles[i].title)*extension=0;
            SetWindowTextW(ctrl[COVER_FIRST+i],tiles[i].title);
        }
        clear_record(&r);
    }
    SetWindowTextW(ctrl[LIB_HEAD],!shelfCount?L"Your bookshelf is empty":L"Your bookshelf");
    EnableWindow(ctrl[LIB_PREVIOUS],shelfPage>0);
    EnableWindow(ctrl[LIB_NEXT],(shelfPage+1)*COVER_COUNT<shelfCount);
    next_cover();
}
static D shelf_background(void){
    return hasBook&&current.theme==2?rgb(52,42,39):rgb(231,216,196);
}
static void paint_cover(DrawItem *d){
    CoverTile *tile=&tiles[d->ctlId-COVER_FIRST];Rect r=d->rc;
    rectfill(d->dc,r,shelf_background());
    int w=imax(1,imin(r.r-unit(8),(r.b-unit(8))*7/10)),h=imax(1,w*10/7);
    Rect book={(r.r-w)/2,r.b-unit(8)-h,(r.r+w)/2,r.b-unit(8)};
    Rect board={0,book.b,r.r,book.b+unit(5)};
    rectfill(d->dc,board,rgb(167,104,84));board.t=board.b;board.b+=unit(2);rectfill(d->dc,board,rgb(116,65,51));
    if(!tile->id)return;
    static const D cloth[]={rgb(48,90,80),rgb(102,65,78),rgb(57,79,109),rgb(133,81,52),rgb(87,85,54)};
    rectfill(d->dc,book,cloth[(unsigned)tile->id%countof(cloth)]);
    Picture *p=&tile->image;
    if(p->pixels){
        int iw=imin(w,imax(1,h*p->w/p->h)),ih=imin(h,imax(1,iw*p->h/p->w));
        DibHead dib={sizeof(dib),p->w,-p->h,1,32,0,0,0,0,0,0};
        SetStretchBltMode(d->dc,4);SetBrushOrgEx(d->dc,0,0,0);
        StretchDIBits(d->dc,book.l+(w-iw)/2,book.t+(h-ih)/2,iw,ih,0,0,p->w,p->h,p->pixels,&dib,0,0x00cc0020);
    }else{
        Rect spine={book.l+unit(4),book.t,book.l+unit(6),book.b};
        rectfill(d->dc,spine,rgb(189,166,127));
        Rect line={book.l+w/4,book.t+h/4,book.r-w/4,book.t+h/4+unit(2)};
        rectfill(d->dc,line,rgb(217,197,154));
        Rect title={book.l+unit(10),line.b+unit(6),book.r-unit(6),book.b-unit(4)};
        H prev=SelectObject(d->dc,fontUI);SetBkMode(d->dc,1);SetTextColor(d->dc,rgb(255,246,222));
        DrawTextW(d->dc,tile->title,-1,&title,0x1|0x10|0x800|0x8000);SelectObject(d->dc,prev);
    }
    if(d->state&0x10)DrawFocusRect(d->dc,&r);
}
