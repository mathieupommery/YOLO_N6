#include "camera_image.h"

/* COCO class order. ASCII uppercase keeps the overlay font small. */
static const char *const classes[] = {
  "PERSONNE", "VELO", "VOITURE", "MOTO", "AVION",
  "BUS", "TRAIN", "CAMION", "BATEAU", "FEU TRICOLORE",
  "BORNE INCENDIE", "STOP", "HORODATEUR", "BANC", "OISEAU",
  "CHAT", "CHIEN", "CHEVAL", "MOUTON", "VACHE",
  "ELEPHANT", "OURS", "ZEBRE", "GIRAFE", "SAC A DOS",
  "PARAPLUIE", "SAC A MAIN", "CRAVATE", "VALISE", "FRISBEE",
  "SKIS", "SNOWBOARD", "BALLON", "CERF VOLANT", "BATTE",
  "GANT BASEBALL", "SKATEBOARD", "SURF", "RAQUETTE", "BOUTEILLE",
  "VERRE A VIN", "TASSE", "FOURCHETTE", "COUTEAU", "CUILLERE",
  "BOL", "BANANE", "POMME", "SANDWICH", "ORANGE",
  "BROCOLI", "CAROTTE", "HOT DOG", "PIZZA", "DONUT",
  "GATEAU", "CHAISE", "CANAPE", "PLANTE", "LIT",
  "TABLE", "TOILETTES", "TV", "PC PORTABLE", "SOURIS",
  "TELECOMMANDE", "CLAVIER", "TELEPHONE", "MICRO ONDES", "FOUR",
  "GRILLE PAIN", "EVIER", "FRIGO", "LIVRE", "HORLOGE",
  "VASE", "CISEAUX", "NOUNOURS", "SECHE CHEVEUX", "BROSSE A DENTS",
};

/* 5x7 columns, bit 0 at the top. */
enum { LETTER_A=10, SPACE=36, PERCENT };
static const uint8_t font[][5]={
  {0x3e,0x51,0x49,0x45,0x3e}, {0x00,0x42,0x7f,0x40,0x00},
  {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31},
  {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39},
  {0x3c,0x4a,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
  {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1e},
  {0x7e,0x11,0x11,0x11,0x7e}, /* A */
  {0x7f,0x49,0x49,0x49,0x36}, /* B */
  {0x3e,0x41,0x41,0x41,0x22}, /* C */
  {0x7f,0x41,0x41,0x22,0x1c}, /* D */
  {0x7f,0x49,0x49,0x49,0x41}, /* E */
  {0x7f,0x09,0x09,0x09,0x01}, /* F */
  {0x3e,0x41,0x49,0x49,0x7a}, /* G */
  {0x7f,0x08,0x08,0x08,0x7f}, /* H */
  {0x00,0x41,0x7f,0x41,0x00}, /* I */
  {0x20,0x40,0x41,0x3f,0x01}, /* J */
  {0x7f,0x08,0x14,0x22,0x41}, /* K */
  {0x7f,0x40,0x40,0x40,0x40}, /* L */
  {0x7f,0x02,0x0c,0x02,0x7f}, /* M */
  {0x7f,0x04,0x08,0x10,0x7f}, /* N */
  {0x3e,0x41,0x41,0x41,0x3e}, /* O */
  {0x7f,0x09,0x09,0x09,0x06}, /* P */
  {0x3e,0x41,0x51,0x21,0x5e}, /* Q */
  {0x7f,0x09,0x19,0x29,0x46}, /* R */
  {0x46,0x49,0x49,0x49,0x31}, /* S */
  {0x01,0x01,0x7f,0x01,0x01}, /* T */
  {0x3f,0x40,0x40,0x40,0x3f}, /* U */
  {0x1f,0x20,0x40,0x20,0x1f}, /* V */
  {0x7f,0x20,0x18,0x20,0x7f}, /* W */
  {0x63,0x14,0x08,0x14,0x63}, /* X */
  {0x07,0x08,0x70,0x08,0x07}, /* Y */
  {0x61,0x51,0x49,0x45,0x43}, /* Z */
  {0,0,0,0,0}, {0x23,0x13,0x08,0x64,0x62}
};

static void draw_label(uint8_t *frame,const CameraDetection *box)
{
  uint8_t text[24];
  unsigned n=0;
  const char *name=classes[box->class_id];
  while (*name && n<sizeof(text)-5U) {
    text[n++]=*name==' ' ? SPACE : LETTER_A+(*name-'A');
    ++name;
  }
  text[n++]=SPACE;
  unsigned score=box->score>=1.f ? 100U :
                 box->score>0.f ? (unsigned)(box->score*100.f+0.5f) : 0U;
  if(score==100U) text[n++]=1;
  text[n++]=(score/10U)%10U;
  text[n++]=score%10U;
  text[n++]=PERCENT;

  const unsigned width=n*6U+4U, height=11U;
  const unsigned bottom=CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT;
  unsigned x=box->x & ~1U, y=box->y;
  if(x+width>CAMERA_WIDTH) x=CAMERA_WIDTH-width;
  if(y<CAMERA_PAD_TOP) y=CAMERA_PAD_TOP;
  y=(y>=CAMERA_PAD_TOP+height) ? y-height : y+2U;
  if(y+height>bottom) y=bottom-height;

  /* Neutral chroma for both pixels of each YUY2 pair. Only luma changes
   * for the white letters. The grey USB padding must remain untouched. */
  uint8_t *top=frame+y*CAMERA_YUY2_PITCH+2U*x;
  for(unsigned row=0;row<height;row++){
    uint8_t *dst=top+row*CAMERA_YUY2_PITCH;
    for(unsigned col=0;col<width;col++) {dst[2*col]=26;dst[2*col+1]=128;}
  }
  for(unsigned i=0;i<n;i++) for(unsigned col=0;col<5;col++){
    uint8_t bits=font[text[i]][col];
    uint8_t *dst=top+2U*CAMERA_YUY2_PITCH+2U*(2U+6U*i+col);
    for(unsigned row=0;row<7;row++)
      if(bits & (1U<<row)) dst[row*CAMERA_YUY2_PITCH]=235;
  }
}

static void red_pair(uint8_t *p,uint32_t x,uint32_t y)
{
  p+=(y*CAMERA_WIDTH+(x&~1U))*2U;
  p[0]=82; p[1]=90; p[2]=82; p[3]=240;
}
void Camera_ImageDrawBoxes(uint8_t *p,const CameraAIResult *r)
{
  for(uint32_t i=0;i<r->count && i<CAMERA_MAX_DETECTIONS;i++) {
    const CameraDetection *b=&r->boxes[i];
    uint32_t x0=b->x,y0=b->y,x1=x0+b->width,y1=y0+b->height;
    if(x0>=CAMERA_WIDTH || y0>=CAMERA_HEIGHT || !b->width || !b->height) continue;
    if(x1>CAMERA_WIDTH) x1=CAMERA_WIDTH;
    if(y1>CAMERA_HEIGHT) y1=CAMERA_HEIGHT;
    /* Keep padding immutable when a model predicts across the letterbox. */
    if(y0<CAMERA_PAD_TOP) y0=CAMERA_PAD_TOP;
    if(y1>CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT) y1=CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT;
    if(y0>=y1) continue;
    /* YUY2 shares chroma between adjacent pixels. Align both edges to
       complete pairs and use a two-pixel border inside the active rows. */
    x0 &= ~1U;
    x1 = (x1-1U) & ~1U;
    --y1;
    for(uint32_t x=x0;x<=x1;x+=2) {
      red_pair(p,x,y0);
      red_pair(p,x,y1);
      if(y1>y0+1U) {
        red_pair(p,x,y0+1U);
        red_pair(p,x,y1-1U);
      }
    }
    for(uint32_t y=y0;y<=y1;y++) {red_pair(p,x0,y);red_pair(p,x1,y);}
  }
  /* Draw labels last, with the highest scoring detection on top. */
  uint32_t count=r->count<CAMERA_MAX_DETECTIONS ? r->count : CAMERA_MAX_DETECTIONS;
  while(count) {
    const CameraDetection *b=&r->boxes[--count];
    if(b->class_id<sizeof(classes)/sizeof(classes[0]) && b->width && b->height && b->x<CAMERA_WIDTH &&
       b->y<CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT && b->y+b->height>CAMERA_PAD_TOP)
      draw_label(p,b);
  }
}
