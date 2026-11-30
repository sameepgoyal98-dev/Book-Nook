#pragma once
#include "win.h"
typedef struct {W *s;int n,cap,failed;} WideBuf;
void add_chars(WideBuf*,const W*,int);
void add_text(WideBuf*,const W*);
W *finish_text(WideBuf*);
W *dupw(const W*);
typedef struct {W *text,*title;int image;} Leaf;
typedef struct Archive Archive;
typedef struct {Leaf *items;int count,cap;Archive *zip;} Book;
typedef struct {B *bytes;int size;} Bytes;
Bytes read_bytes(const W*,int);
Bytes unzip_at(Archive*,int);
int open_text_book(const W*path,int is_epub,Book*book,W**error);
void free_book(Book*);
typedef struct {int w,h;D *pixels;} Picture;
void free_picture(Picture*);
int epub_cover(const W*,Picture*);
int pdf_cover(const W*,Picture*);
int decode_picture(const B*,int,Picture*);
typedef struct {int seq,page,wantWidth;W *path;} PdfJob;
typedef struct {int seq,page,count;HR error;Picture image;} PdfResult;
int pdf_start(H window);
void pdf_request(PdfJob*);
void pdf_stop(void);
#define PDF_DONE (WM_APP+16)
