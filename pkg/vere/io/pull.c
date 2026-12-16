/// @file
///
/// files in other ships' namespaces, read a piece at a time.
///
/// what a ship publishes may be long, and arvo reads it whole, or not at
/// all: and what arvo reads is in the event log for good. eyre, though,
/// will give a range of anything in its ship's namespace that has a mime
/// type, at a path of its own (/e/x/[case]/[desk]/range/[from]/[to]/...).
/// so a file that's published is read here as many short pages, by the
/// runtime (see u3_mesa_read_open()), each only as it's wanted: to be
/// sent to a browser (see http.c), or kept, all of it, once (see cttp.c).
///
/// a page is shorter than a far atom (see noun/far.h), so that nothing is
/// stored to serve it, or to read it.

#include "vere.h"

#include "noun.h"
#include "ship.h"

#define PULL_PAGE  983040ULL  //  bytes: 960 KiB
#define PULL_MOST  6          //  pages had or asked for, at most

/* _pull_page: a piece of the file.
*/
typedef struct _pull_page {
  struct _u3_pull*   pul_u;
  c3_d               num_d;           //  which
  u3_mesa_read*      red_u;           //  being read, or
  c3_y*              buf_y;           //  had
  c3_d               len_d;
  struct _pull_page* nex_u;           //  the one after it
} _pull_page;

/* u3_pull: see vere.h
*/
struct _u3_pull {
  u3_pull_calls cal_u;
  void*         ptr_v;
  c3_d          her_d[2];
  c3_c*         pre_c;                //  the path, up to the range
  c3_c*         pos_c;                //    and after it
  c3_d          beg_d;                //  first byte
  c3_d          end_d;                //  last byte
  c3_d          tot_d;                //  how long it is, once it's known
  c3_d          giv_d;                //  next byte to give
  c3_d          nex_d;                //  next page to ask for
  c3_h          ahe_h;                //  how many pages to have or ask for
  c3_t          hed_t;                //  the length is known, and told
  c3_t          wan_t;                //  more is wanted
  c3_t          bus_t;                //  in a call that may drop us
  c3_t          ded_t;                //  dropped in one
  _pull_page*   pag_u;                //  in order
};

/* _pull_free(): free a pull, and stop what it's reading.
*/
static void
_pull_free(u3_pull* pul_u)
{
  while ( pul_u->pag_u ) {
    _pull_page* pag_u = pul_u->pag_u;

    pul_u->pag_u = pag_u->nex_u;
    if ( pag_u->red_u ) {
      u3_mesa_read_drop(pag_u->red_u);
    }
    c3_free(pag_u->buf_y);
    c3_free(pag_u);
  }
  c3_free(pul_u->pre_c);
  c3_free(pul_u->pos_c);
  c3_free(pul_u);
}

/* _pull_end(): tell of the end, and free.
*/
static void
_pull_end(u3_pull* pul_u, const c3_c* err_c)
{
  pul_u->bus_t = 1;
  if ( !pul_u->ded_t ) {
    pul_u->cal_u.end_f(pul_u->ptr_v, err_c);
  }
  _pull_free(pul_u);
}

/* _pull_etch_ud(): a number as hoon writes it, 1.234.567.
*/
static void
_pull_etch_ud(c3_d num_d, c3_c out_c[32])
{
  c3_c tmp_c[24];
  c3_w len_w = sprintf(tmp_c, "%" PRIu64, num_d);
  c3_w out_w = 0;

  for ( c3_w i_w = 0; i_w < len_w; i_w++ ) {
    if ( i_w && (0 == ((len_w - i_w) % 3)) ) {
      out_c[out_w++] = '.';
    }
    out_c[out_w++] = tmp_c[i_w];
  }
  out_c[out_w] = 0;
}

static void
_pull_page_cb(void* ptr_v, u3_weak pag, const c3_c* err_c);

/* _pull_ask(): ask for the pages that come next, as far ahead as we go.
**   no if one can't be asked for.
*/
static c3_o
_pull_ask(u3_pull* pul_u)
{
  _pull_page** las_u = &pul_u->pag_u;
  c3_h         hav_h = 0;

  while ( *las_u ) {
    las_u = &(*las_u)->nex_u;
    hav_h++;
  }

  //  one, until we know how many there are
  //
  while (  (hav_h < (pul_u->hed_t ? pul_u->ahe_h : 1))
        && (!pul_u->hed_t || (pul_u->nex_d <= (pul_u->end_d / PULL_PAGE))) )
  {
    _pull_page* pag_u = c3_calloc(sizeof(*pag_u));
    c3_d        beg_d = pul_u->nex_d * PULL_PAGE;
    c3_c        beg_c[32], end_c[32];
    c3_z        siz_z = strlen(pul_u->pre_c) + strlen(pul_u->pos_c) + 80;
    c3_c*       pax_c = c3_malloc(siz_z);

    pag_u->pul_u = pul_u;
    pag_u->num_d = pul_u->nex_d++;
    *las_u = pag_u;
    las_u  = &pag_u->nex_u;
    hav_h++;

    _pull_etch_ud(beg_d, beg_c);
    _pull_etch_ud(beg_d + (PULL_PAGE - 1), end_c);
    snprintf(pax_c, siz_z, "%s/%s/%s%s",
             pul_u->pre_c, beg_c, end_c, pul_u->pos_c);

    pag_u->red_u = u3_mesa_read_open(pul_u->her_d, pax_c, pag_u,
                                     _pull_page_cb);
    c3_free(pax_c);

    if ( !pag_u->red_u ) {
      return c3n;
    }
  }
  return c3y;
}

/* _pull_give(): give what's next, if it's wanted and had.
*/
static void
_pull_give(u3_pull* pul_u)
{
  _pull_page* pag_u;

  while (  pul_u->wan_t
        && (pag_u = pul_u->pag_u)
        && pag_u->buf_y )
  {
    c3_d off_d = pul_u->giv_d - (pag_u->num_d * PULL_PAGE);
    c3_d len_d = c3_min(pag_u->len_d - off_d,
                        (pul_u->end_d + 1) - pul_u->giv_d);

    pul_u->pag_u  = pag_u->nex_u;
    pul_u->wan_t  = 0;
    pul_u->giv_d += len_d;

    if ( pul_u->ahe_h < PULL_MOST ) {
      pul_u->ahe_h++;
    }

    pul_u->bus_t = 1;
    pul_u->cal_u.dat_f(pul_u->ptr_v, pag_u->buf_y + off_d, len_d);
    pul_u->bus_t = 0;
    c3_free(pag_u->buf_y);
    c3_free(pag_u);

    if ( pul_u->ded_t ) {
      _pull_free(pul_u);
      return;
    }
    if ( pul_u->giv_d > pul_u->end_d ) {
      _pull_end(pul_u, 0);
      return;
    }
    if ( c3n == _pull_ask(pul_u) ) {
      _pull_end(pul_u, "can't ask");
      return;
    }
  }
}

/* _pull_head(): a header's value, or u3_none. RETAINS.
*/
static u3_weak
_pull_head(u3_noun hed, const c3_c* nam_c)
{
  u3_noun i_hed, nam, val;

  while ( c3y == u3r_cell(hed, &i_hed, &hed) ) {
    if (  (c3y == u3r_cell(i_hed, &nam, &val))
       && (c3y == u3ud(nam))
       && (c3y == u3ud(val))
       && (c3y == u3r_sing_c(nam_c, nam)) )
    {
      return val;
    }
  }
  return u3_none;
}

/* _pull_page_cb(): a page has come: [mark cache-entry], as eyre has it.
*/
static void
_pull_page_cb(void* ptr_v, u3_weak pag, const c3_c* err_c)
{
  _pull_page* pag_u = ptr_v;
  u3_pull*    pul_u = pag_u->pul_u;
  c3_c        typ_c[256];
  c3_d        tot_d = 0;
  c3_h        sas_h = 0;

  pag_u->red_u = 0;

  if ( u3_none == pag ) {
    _pull_end(pul_u, err_c);
    return;
  }

  //  [mark auth %payload [status headers] ~ length bytes]
  //
  {
    u3_noun tag, sas, hed, dat, len, byt;
    u3_weak typ, ran;

    err_c = "strange page";
    if (  (c3y == u3r_mean(pag, {14, &tag}, {60, &sas}, {61, &hed}, {31, &dat}))
       && (c3y == u3r_sing_c("payload", tag))
       && (c3y == u3r_safe_half(sas, &sas_h))
       && (u3_none != (ran = _pull_head(hed, "content-range"))) )
    {
      c3_c* ran_c = u3r_string(ran);
      c3_d  beg_d, end_d;

      if ( 416 == sas_h ) {
        if ( 1 == sscanf(ran_c, "bytes */%" SCNu64, &tot_d) ) {
          err_c = 0;
        }
      }
      else if (  ((200 == sas_h) || (206 == sas_h))
              && (3 == sscanf(ran_c, "bytes %" SCNu64 "-%" SCNu64 "/%" SCNu64,
                              &beg_d, &end_d, &tot_d))
              && (beg_d == (pag_u->num_d * PULL_PAGE))
              && (end_d >= beg_d)
              && (end_d < tot_d)
              && ((end_d + 1) == c3_min(beg_d + PULL_PAGE, tot_d))
              && (c3y == u3r_mean(dat, {6, &len}, {7, &byt}))
              && (c3y == u3ud(byt))
              && (c3y == u3r_sing(len, (end_d + 1) - beg_d))
              && (u3_none != (typ = _pull_head(hed, "content-type")))
              && (u3r_met(3, typ) < sizeof(typ_c)) )
      {
        err_c = 0;
        memset(typ_c, 0, sizeof(typ_c));
        u3r_bytes(0, sizeof(typ_c) - 1, (c3_y*)typ_c, typ);
        pag_u->len_d = (end_d + 1) - beg_d;
        pag_u->buf_y = c3_malloc(pag_u->len_d);
        u3r_bytes(0, pag_u->len_d, pag_u->buf_y, byt);
      }
      c3_free(ran_c);
    }
    u3z(pag);
  }

  if ( err_c ) {
    _pull_end(pul_u, err_c);
    return;
  }

  //  the first of them: now we know what it is that was asked for
  //
  if ( !pul_u->hed_t ) {
    pul_u->tot_d = tot_d;

    if ( c3_d_max == pul_u->beg_d ) {
      pul_u->beg_d = ( pul_u->end_d >= tot_d ) ? 0 : (tot_d - pul_u->end_d);
      pul_u->end_d = tot_d - 1;
    }
    else {
      pul_u->end_d = c3_min(pul_u->end_d, tot_d - 1);
    }

    if ( !tot_d || (pul_u->beg_d >= tot_d) ) {
      pul_u->bus_t = 1;
      pul_u->cal_u.hed_f(pul_u->ptr_v, 416, "", 0, 0, tot_d);
      _pull_end(pul_u, 0);
      return;
    }

    pul_u->hed_t = 1;
    pul_u->giv_d = pul_u->beg_d;

    //  the last bytes were asked for: it was read for its length
    //
    if ( pag_u->num_d != (pul_u->beg_d / PULL_PAGE) ) {
      pul_u->pag_u = 0;
      pul_u->nex_d = pul_u->beg_d / PULL_PAGE;
      c3_free(pag_u->buf_y);
      c3_free(pag_u);
    }

    pul_u->bus_t = 1;
    {
      c3_d len_d = (pul_u->end_d + 1) - pul_u->beg_d;

      pul_u->cal_u.hed_f(pul_u->ptr_v, ( len_d == tot_d ) ? 200 : 206,
                         typ_c, pul_u->beg_d, len_d, tot_d);
    }
    pul_u->bus_t = 0;

    if ( pul_u->ded_t ) {
      _pull_free(pul_u);
      return;
    }
    if ( c3n == _pull_ask(pul_u) ) {
      _pull_end(pul_u, "can't ask");
      return;
    }
  }
  else if ( (416 == sas_h) || (tot_d != pul_u->tot_d) ) {
    _pull_end(pul_u, "it changed");
    return;
  }

  _pull_give(pul_u);
}

/* _pull_path(): write a path as text. RETAINS.
*/
static c3_c*
_pull_path(u3_noun pax)
{
  c3_c*   out_c = c3_malloc(1);
  c3_z    len_z = 0;
  u3_noun i_pax;

  while ( c3y == u3r_cell(pax, &i_pax, &pax) ) {
    c3_w met_w;

    if ( c3n == u3ud(i_pax) ) {
      c3_free(out_c);
      return 0;
    }
    met_w = u3r_met(3, i_pax);
    out_c = c3_realloc(out_c, len_z + met_w + 2);
    out_c[len_z++] = '/';
    u3r_bytes(0, met_w, (c3_y*)out_c + len_z, i_pax);
    len_z += met_w;
  }
  out_c[len_z] = 0;
  return out_c;
}

/* u3_pull_open(): see vere.h
*/
u3_pull*
u3_pull_open(u3_noun who, u3_noun des, u3_noun cas, u3_noun pur,
             c3_d beg_d, c3_d end_d,
             const u3_pull_calls* cal_u, void* ptr_v)
{
  u3_noun  her = u3dc("slaw", 'p', u3k(who));
  u3_pull* pul_u;
  c3_c*    pre_c;
  c3_c*    pos_c;

  if ( c3n == u3du(her) ) {
    u3z(her);
    return 0;
  }

  {
    u3_noun pre = u3nl('e', 'x', u3k(cas), u3k(des), u3i_string("range"));
    pre_c = _pull_path(pre);
    pos_c = _pull_path(pur);
    u3z(pre);
  }

  if ( !pre_c || !pos_c ) {
    c3_free(pre_c);
    c3_free(pos_c);
    u3z(her);
    return 0;
  }

  pul_u = c3_calloc(sizeof(*pul_u));
  pul_u->cal_u = *cal_u;
  pul_u->ptr_v = ptr_v;
  pul_u->pre_c = pre_c;
  pul_u->pos_c = pos_c;
  pul_u->beg_d = beg_d;
  pul_u->end_d = end_d;
  pul_u->nex_d = ( c3_d_max == beg_d ) ? 0 : (beg_d / PULL_PAGE);
  pul_u->ahe_h = 2;
  u3r_chubs(0, 2, pul_u->her_d, u3t(her));
  u3z(her);

  if ( c3n == _pull_ask(pul_u) ) {
    _pull_free(pul_u);
    return 0;
  }
  return pul_u;
}

/* u3_pull_want(): see vere.h
*/
void
u3_pull_want(u3_pull* pul_u)
{
  pul_u->wan_t = 1;

  if ( !pul_u->bus_t ) {
    _pull_give(pul_u);
  }
}

/* u3_pull_drop(): see vere.h
*/
void
u3_pull_drop(u3_pull* pul_u)
{
  if ( pul_u->bus_t ) {
    pul_u->ded_t = 1;
  }
  else {
    _pull_free(pul_u);
  }
}
