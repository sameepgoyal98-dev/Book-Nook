#pragma once
#include "reader.h"
#define SHARE_RESULT (WM_APP+24)
int share_page(H reader,const W*text,const Picture*image,const W*chat);
W *chat_link(const W*url);
void cancel_paste(void);
int google_meaning(H reader,const W*word);
W *clipboard_word(H reader);
