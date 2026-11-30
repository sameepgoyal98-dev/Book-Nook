#pragma once
#include "reader.h"
enum { K_TEXT, K_EPUB, K_PDF };
typedef struct {int id,kind,page,scroll,zoom,theme,warmth;W *title,*file;} Record;
typedef void (*ListRow)(int,const W*,void*);
int store_open(void);
void store_close(void);
int import_book(const W*,int,int*);
int stored_book(int,Record*);
void clear_record(Record*);
int last_book(void);
int delete_book(int id);
void clean_deleted_files(void);
int save_position(Record*);
int mark_present(int,int);
int change_mark(int,int);
int list_books(ListRow,void*);
int list_marks(int,ListRow,void*);
typedef void(*HighlightRow)(int,int,int,int,void*);
int annotation(int book,int page,int type,int a,int b,int c,int d);
void each_annotation(int book,int page,int type,HighlightRow cb,void*ctx);
int undo_annotation(int book,int page);
int orientation(int book,int value);
W *reading_chat(void);
int save_reading_chat(const W *url);
