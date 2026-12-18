#include "mesh_internal.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
/* Bounds of the 2D profile mesh (3 Dec 2026: were 30,000 triangles, 50,000 edges and 50,000 points since 13 Oct). A refinement level
   starts only below LAB_FEM_PROFILE_TRIANGLES, so a profile reaches four times that at most: about 1.6 M triangles, 40 bytes each.
   The old bound stopped the NAFEMS LE1 membrane at 0.2 m elements. What decides whether a mesh may be solved is the memory estimate
   of the study (lab_structural_check_budget), computed before the matrix exists. */
#define LAB_FEM_PROFILE_TRIANGLES 400000
#define LAB_FEM_PROFILE_POINTS 1000000
typedef struct {LabVec2 p;LabId element;unsigned side;} Vertex;
typedef struct {Vertex *v;size_t count;} Ring;
static double orient(LabVec2 a,LabVec2 b,LabVec2 c){return lab_orient2d(a.x,a.y,b.x,b.y,c.x,c.y);}
static bool same(LabVec2 a,LabVec2 b){return a.x==b.x&&a.y==b.y;}
static bool inside(LabVec2 p,LabVec2 a,LabVec2 b,LabVec2 c){return orient(a,b,p)>=-1e-24&&orient(b,c,p)>=-1e-24&&orient(c,a,p)>=-1e-24;}
static uint32_t point(FemProfile *m,LabVec2 p){
 for(size_t i=0;i<m->count;i++)if(same(m->points[i],p))return (uint32_t)i;
 if(m->count>=LAB_FEM_PROFILE_POINTS)return UINT32_MAX;
 LabVec2 *v=realloc(m->points,(m->count+1)*sizeof *v);if(!v)return UINT32_MAX;m->points=v;v[m->count]=p;return (uint32_t)m->count++;
}
static bool triangle(FemProfile *m,LabVec2 a,LabVec2 b,LabVec2 c){
 FemTriangle t={{point(m,a),point(m,b),point(m,c)}};for(unsigned i=0;i<3;i++)if(t.v[i]==UINT32_MAX)return false;
 FemTriangle *v=realloc(m->triangles,(m->triangle_count+1)*sizeof *v);if(!v)return false;m->triangles=v;v[m->triangle_count++]=t;return true;
}
void fem_profile_free(FemProfile *p){free(p->points);free(p->triangles);free(p->edges);memset(p,0,sizeof *p);}
static bool crossing(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 d){
    if(same(a,c)||same(a,d)||same(b,c)||same(b,d))return false;
    double x=orient(a,b,c),y=orient(a,b,d),u=orient(c,d,a),v=orient(c,d,b);
    return ((x>0)!=(y>0)) && ((u>0)!=(v>0));
}
static bool ring_contains(const Ring *r,LabVec2 p){bool in=false;for(size_t i=0,j=r->count-1;i<r->count;j=i++) {LabVec2 a=r->v[i].p,b=r->v[j].p;if((a.y>p.y)!=(b.y>p.y) && a.x+(p.y-a.y)*(b.x-a.x)/(b.y-a.y)>p.x)in=!in;}return in;}
static bool bridge_visible(const Ring *poly,LabVec2 a,LabVec2 b,const Ring *rings,const LabProfile *profile,size_t outer){
    for(size_t i=0;i<poly->count;i++)if(crossing(a,b,poly->v[i].p,poly->v[(i+1)%poly->count].p))return false;
    for(size_t i=0;i<profile->count;i++)if(profile->loops[i].parent==(int)outer)for(size_t j=0;j<rings[i].count;j++)if(crossing(a,b,rings[i].v[j].p,rings[i].v[(j+1)%rings[i].count].p))return false;
    LabVec2 middle={(a.x+b.x)/2,(a.y+b.y)/2};if(!ring_contains(&rings[outer],middle))return false;
    for(size_t i=0;i<profile->count;i++)if(profile->loops[i].parent==(int)outer && ring_contains(&rings[i],middle))return false;
    return true;
}
static LabCode triangulate(FemProfile *m,const LabProfile *p,Ring *rings){
    for(size_t outer=0;outer<p->count;outer++)if(!(p->loops[outer].depth&1)){
        Ring poly={.count=rings[outer].count};poly.v=malloc(poly.count*sizeof *poly.v);if(!poly.v)return LAB_OOM;memcpy(poly.v,rings[outer].v,poly.count*sizeof *poly.v);
        for(size_t hole=0;hole<p->count;hole++)if(p->loops[hole].parent==(int)outer){
            const Ring *h=&rings[hole];size_t ai=SIZE_MAX,bi=0;double best=INFINITY;
            for(size_t a=0;a<poly.count;a++)for(size_t z=0;z<h->count;z++){double d=hypot(poly.v[a].p.x-h->v[z].p.x,poly.v[a].p.y-h->v[z].p.y);if(d<best && bridge_visible(&poly,poly.v[a].p,h->v[z].p,rings,p,outer)){ai=a;bi=z;best=d;}}
            if(ai==SIZE_MAX){free(poly.v);return LAB_EVALUATION;}
            Vertex *v=malloc((poly.count+h->count+2)*sizeof *v);if(!v){free(poly.v);return LAB_OOM;}size_t n=0;
            for(size_t i=0;i<=ai;i++)v[n++]=poly.v[i];
            for(size_t i=0;i<=h->count;i++)v[n++]=h->v[(bi+i)%h->count];
            v[n++]=poly.v[ai];for(size_t i=ai+1;i<poly.count;i++)v[n++]=poly.v[i];free(poly.v);poly=(Ring){v,n};
        }
        size_t remaining=poly.count,cursor=0,stalled=0;
        while(remaining>2){
            size_t a=cursor%remaining,z=(a+1)%remaining,c=(a+2)%remaining;LabVec2 av=poly.v[a].p,bv=poly.v[z].p,cv=poly.v[c].p;bool ear=orient(av,bv,cv)>1e-20;
            if(ear)for(size_t j=0;j<remaining;j++)if(j!=a&&j!=z&&j!=c && !same(poly.v[j].p,av)&&!same(poly.v[j].p,bv)&&!same(poly.v[j].p,cv)&&inside(poly.v[j].p,av,bv,cv)){ear=false;break;}
            if(ear){if(!triangle(m,av,bv,cv)){free(poly.v);return LAB_OOM;}memmove(&poly.v[z],&poly.v[z+1],(remaining-z-1)*sizeof *poly.v);remaining--;cursor=a? a-1:0;stalled=0;}
            else {cursor++;if(++stalled>remaining*2){free(poly.v);return LAB_EVALUATION;}}
        }free(poly.v);
    }
    return LAB_OK;
}

/* Deterministic local diagonal flips improve ear-clipping slivers while retaining
   every boundary edge. Only convex quadrilaterals with a strict quality gain
   are flipped; bounded passes prevent an unbounded meshing loop. */
static double triangle_quality(const FemProfile *m,uint32_t a,uint32_t b,uint32_t c){LabVec2 p=m->points[a],q=m->points[b],r=m->points[c];double area=orient(p,q,r);double pq=hypot(p.x-q.x,p.y-q.y),qr=hypot(q.x-r.x,q.y-r.y),rp=hypot(r.x-p.x,r.y-p.y);return area/(pq*pq+qr*qr+rp*rp);}
static void improve(FemProfile *m){
 if(m->triangle_count>4096)return;
 for(unsigned pass=0;pass<32;pass++){bool changed=false;for(size_t i=0;i<m->triangle_count;i++)for(size_t j=i+1;j<m->triangle_count;j++){
  FemTriangle a=m->triangles[i],b=m->triangles[j];uint32_t common[2],opposite[2]={0};unsigned shared=0;
  for(unsigned k=0;k<3;k++){bool found=false;for(unsigned z=0;z<3;z++)if(a.v[k]==b.v[z])found=true;if(found&&shared<2)common[shared++]=a.v[k];else opposite[0]=a.v[k];}if(shared!=2)continue;
  for(unsigned k=0;k<3;k++)if(b.v[k]!=common[0]&&b.v[k]!=common[1])opposite[1]=b.v[k];
  uint32_t c=common[0],d=common[1],u=opposite[0],v=opposite[1];double o1=orient(m->points[u],m->points[v],m->points[c]),o2=orient(m->points[u],m->points[v],m->points[d]);if(o1*o2>=0)continue;
  FemTriangle x={{u,v,c}},y={{v,u,d}};if(o1<0){x=(FemTriangle){{v,u,c}};y=(FemTriangle){{u,v,d}};}
  double old=fmin(triangle_quality(m,a.v[0],a.v[1],a.v[2]),triangle_quality(m,b.v[0],b.v[1],b.v[2])),fresh=fmin(triangle_quality(m,x.v[0],x.v[1],x.v[2]),triangle_quality(m,y.v[0],y.v[1],y.v[2]));
  if(fresh>old*(1+1e-10)){m->triangles[i]=x;m->triangles[j]=y;changed=true;}
 }
 if(!changed)break;}
}
/* The base: boundary rings (arcs sampled at h and 0.2 rad), ear clipping with hole bridges, bounded flips, the boundary edges. */
static LabCode profile_base(const LabProfile *p,double h,FemProfile *out){
 memset(out,0,sizeof *out);Ring *rings=calloc(p->count,sizeof *rings);if(!rings)return LAB_OOM;LabCode error=LAB_OK;
 for(size_t i=0;i<p->count&&!error;i++){
  const LabLoop *l=p->loops+i;size_t count=0;
  for(size_t j=0;j<l->count;j++){const LabCurve *c=l->curves+j;double n=c->arc?fmax(ceil(fabs(c->sweep)/.2),ceil(fabs(c->sweep)*c->radius/h)):1;if(n>2048){error=LAB_EVALUATION;break;}count+=(size_t)n;}
  if(error)break;
  rings[i].v=calloc(count,sizeof(Vertex));if(!rings[i].v){error=LAB_OOM;break;}
  for(size_t j=0;j<l->count;j++){const LabCurve *c=l->curves+j;unsigned n=c->arc?(unsigned)fmax(ceil(fabs(c->sweep)/.2),ceil(fabs(c->sweep)*c->radius/h)):1;for(unsigned k=0;k<n;k++)rings[i].v[rings[i].count++]=(Vertex){lab_curve_point(c,(double)k/n),c->element,c->side};}
 }
 if(!error)error=triangulate(out,p,rings);
 if(!error)improve(out);
 for(size_t i=0;i<p->count&&!error;i++)for(size_t j=0;j<rings[i].count;j++){
  Vertex a=rings[i].v[j],b=rings[i].v[(j+1)%rings[i].count];FemEdge e={point(out,a.p),point(out,b.p),a.element,a.side};
  FemEdge *v=realloc(out->edges,(out->edge_count+1)*sizeof *v);if(!v||e.a==UINT32_MAX||e.b==UINT32_MAX){if(v)out->edges=v;error=LAB_OOM;break;}out->edges=v;v[out->edge_count++]=e;
 }
 for(size_t i=0;i<p->count;i++)free(rings[i].v);
 free(rings);
 return error;
}
LabResult fem_profile(const LabProfile *p,double h,FemProfile *out){
 LabCode error=profile_base(p,h,out);
 /* Uniform conforming red refinement: identical shared edge midpoints are merged.
    Curved boundary chords follow the input mesh-size-controlled curve sampling. */
 for(unsigned level=0;!error&&level<16;level++){
  double longest=0;for(size_t i=0;i<out->triangle_count;i++)for(unsigned j=0;j<3;j++){LabVec2 a=out->points[out->triangles[i].v[j]],b=out->points[out->triangles[i].v[(j+1)%3]];longest=fmax(longest,hypot(a.x-b.x,a.y-b.y));}
  if(longest<=h*1.001)break;
  if(out->triangle_count>LAB_FEM_PROFILE_TRIANGLES||out->edge_count>2*LAB_FEM_PROFILE_TRIANGLES){error=LAB_EVALUATION;break;}
  size_t nt=out->triangle_count,ne=out->edge_count;FemTriangle *tri=malloc(nt*4*sizeof *tri);FemEdge *edges=malloc(ne*2*sizeof *edges);
  if(!tri||!edges){free(tri);free(edges);error=LAB_OOM;break;}
  for(size_t i=0;i<nt&&!error;i++){
   uint32_t v[3],m[3];memcpy(v,out->triangles[i].v,sizeof v);
   for(unsigned j=0;j<3;j++){LabVec2 a=out->points[v[j]],b=out->points[v[(j+1)%3]];m[j]=point(out,(LabVec2){(a.x+b.x)*.5,(a.y+b.y)*.5});if(m[j]==UINT32_MAX)error=LAB_OOM;}
   tri[4*i]=(FemTriangle){{v[0],m[0],m[2]}};tri[4*i+1]=(FemTriangle){{m[0],v[1],m[1]}};tri[4*i+2]=(FemTriangle){{m[2],m[1],v[2]}};tri[4*i+3]=(FemTriangle){{m[0],m[1],m[2]}};
  }
  for(size_t i=0;i<ne&&!error;i++){FemEdge e=out->edges[i];LabVec2 a=out->points[e.a],b=out->points[e.b];uint32_t m=point(out,(LabVec2){(a.x+b.x)*.5,(a.y+b.y)*.5});if(m==UINT32_MAX){error=LAB_OOM;break;}edges[2*i]=e;edges[2*i].b=m;edges[2*i+1]=e;edges[2*i+1].a=m;}
  free(out->triangles);free(out->edges);out->triangles=tri;out->triangle_count=nt*4;out->edges=edges;out->edge_count=ne*2;
 }
 if(error)fem_profile_free(out);
 return lab_result(error,0,error?"FEM_MESH_FAILED: profile triangulation, allocation or size limit":"independent FEM profile");
}

/* ---- Graded profile (3 Dec 2026): constrained Delaunay refinement to a size field ----
   The ear-clipped base becomes constrained Delaunay by Lawson flips, then Ruppert's refinement inserts circumcentres of triangles
   that are too large for the size field or badly shaped, splitting a boundary edge instead when the circumcentre lies beyond it or
   in its diametral circle (see ruppert()). Neighbour links make every step local. Boundary edges keep their CAD reference
   (element, side) in both halves; a midpoint on a circular arc goes onto the arc. */
typedef struct {uint32_t v[3];int32_t nb[3],be[3];} Tri;   /* edge j: v[j] -> v[j+1]; nb: neighbour across it; be: boundary edge index */
typedef struct {FemProfile *m;Tri *t;size_t n,cap,point_cap,edge_cap;const LabProfile *profile;} Graded;
static double edge_length(const Graded *g,uint32_t a,uint32_t b){LabVec2 p=g->m->points[a],q=g->m->points[b];return hypot(p.x-q.x,p.y-q.y);}
static unsigned longest(const Graded *g,size_t t){   /* deterministic: the longest edge, ties to the smaller vertex pair */
 const Tri *x=g->t+t;unsigned best=0;double length=-1;uint32_t key0=0,key1=0;
 for(unsigned j=0;j<3;j++){uint32_t a=x->v[j],b=x->v[(j+1)%3],lo=a<b?a:b,hi=a<b?b:a;double l=edge_length(g,a,b);
  if(l>length||(l==length&&(lo<key0||(lo==key0&&hi<key1)))){best=j;length=l;key0=lo;key1=hi;}}
 return best;
}
static int32_t new_point(Graded *g,LabVec2 p){
 FemProfile *m=g->m;if(m->count>=LAB_FEM_PROFILE_POINTS)return -1;
 if(m->count==g->point_cap){size_t c=g->point_cap?2*g->point_cap:1024;LabVec2 *v=realloc(m->points,c*sizeof *v);if(!v)return -1;m->points=v;g->point_cap=c;}
 m->points[m->count]=p;return (int32_t)m->count++;
}
static int32_t new_tri(Graded *g){
 if(g->n>=(size_t)4*LAB_FEM_PROFILE_TRIANGLES)return -1;
 if(g->n==g->cap){size_t c=g->cap?2*g->cap:1024;Tri *v=realloc(g->t,c*sizeof *v);if(!v)return -1;g->t=v;g->cap=c;}
 return (int32_t)g->n++;
}
static int32_t new_edge(Graded *g,FemEdge e){
 FemProfile *m=g->m;if(m->edge_count==g->edge_cap){size_t c=g->edge_cap?2*g->edge_cap:1024;FemEdge *v=realloc(m->edges,c*sizeof *v);if(!v)return -1;m->edges=v;g->edge_cap=c;}
 m->edges[m->edge_count]=e;return (int32_t)m->edge_count++;
}
/* The midpoint of a boundary edge on a circular arc goes onto the arc, not onto the chord (3 Dec 2026): left on the chord, a graded
   boundary keeps the coarse chords of the base sampling, and each chord vertex of a hole is a re-entrant corner of the material
   whose stress grows without bound under refinement (Kirsch: K_t 2.91, 3.09, 3.31 at 2, 1, 0.5 mm). Falls back to the chord
   midpoint if the move would invert the triangle on the edge. */
static const LabCurve *edge_arc(const Graded *g,LabId element,unsigned side){
 const LabProfile *p=g->profile;
 for(size_t i=0;i<p->count;i++)for(size_t j=0;j<p->loops[i].count;j++){const LabCurve *c=p->loops[i].curves+j;if(c->arc&&c->element==element&&c->side==side)return c;}
 return NULL;
}
static LabVec2 boundary_midpoint(const Graded *g,const FemEdge *e,LabVec2 pa,LabVec2 pb,LabVec2 pc){
 LabVec2 chord={(pa.x+pb.x)*.5,(pa.y+pb.y)*.5};const LabCurve *c=edge_arc(g,e->element,e->side);if(!c)return chord;
 double ta=atan2(pa.y-c->center.y,pa.x-c->center.x),tb=atan2(pb.y-c->center.y,pb.x-c->center.x),d=tb-ta;
 while(d>LAB_PI)d-=2*LAB_PI;while(d<-LAB_PI)d+=2*LAB_PI;
 double t=ta+.5*d;LabVec2 m={c->center.x+c->radius*cos(t),c->center.y+c->radius*sin(t)};
 return orient(pa,m,pc)>0&&orient(m,pb,pc)>0?m:chord;
}
static void relink(Graded *g,int32_t t,int32_t from,int32_t to){if(t<0)return;for(unsigned j=0;j<3;j++)if(g->t[t].nb[j]==from)g->t[t].nb[j]=to;}
/* Split triangle t (and its neighbour across edge j) at the midpoint of edge j. false on allocation or size bound. */
static bool bisect(Graded *g,int32_t t,unsigned j){
 Tri x=g->t[t];uint32_t a=x.v[j],b=x.v[(j+1)%3],c=x.v[(j+2)%3];int32_t u=x.nb[j];
 LabVec2 pa=g->m->points[a],pb=g->m->points[b],mid={(pa.x+pb.x)*.5,(pa.y+pb.y)*.5};
 if(u<0&&x.be[j]>=0)mid=boundary_midpoint(g,g->m->edges+x.be[j],pa,pb,g->m->points[c]);
 int32_t m=new_point(g,mid);if(m<0)return false;
 int32_t t2=new_tri(g);if(t2<0)return false;
 int32_t u2=-1;Tri y;memset(&y,0,sizeof y);unsigned k=0;
 if(u>=0){y=g->t[u];while(k<3&&!(y.v[k]==b&&y.v[(k+1)%3]==a))k++;if(k==3)return false;u2=new_tri(g);if(u2<0)return false;}
 Tri *T=g->t;
 T[t]=(Tri){{a,(uint32_t)m,c},{-1,t2,x.nb[(j+2)%3]},{-1,-1,x.be[(j+2)%3]}};
 T[t2]=(Tri){{(uint32_t)m,b,c},{-1,x.nb[(j+1)%3],t},{-1,x.be[(j+1)%3],-1}};
 relink(g,x.nb[(j+1)%3],t,t2);
 if(u>=0){
  uint32_t d=y.v[(k+2)%3];
  T[u]=(Tri){{b,(uint32_t)m,d},{t2,u2,y.nb[(k+2)%3]},{-1,-1,y.be[(k+2)%3]}};
  T[u2]=(Tri){{(uint32_t)m,a,d},{t,y.nb[(k+1)%3],u},{-1,y.be[(k+1)%3],-1}};
  relink(g,y.nb[(k+1)%3],u,u2);
  T[t].nb[0]=u2;T[t2].nb[0]=u;
 }else{
  int32_t be=x.be[j];if(be<0)return false;FemEdge e=g->m->edges[be],half=e;
  if(e.a==a){g->m->edges[be].b=(uint32_t)m;half.a=(uint32_t)m;int32_t n=new_edge(g,half);if(n<0)return false;T[t].be[0]=be;T[t2].be[0]=n;}
  else{g->m->edges[be].b=(uint32_t)m;half.a=(uint32_t)m;half.b=a;int32_t n=new_edge(g,half);if(n<0)return false;T[t2].be[0]=be;T[t].be[0]=n;}
 }
 return true;
}
/* Constrained Delaunay by Lawson flips (3 Dec 2026): an interior edge (a,b) shared by (a,b,c) and (b,a,d) is flipped to (c,d) when d
   lies strictly inside the circumcircle of (a,b,c). Boundary edges (the constraints) never flip. Each pass is linear thanks to the
   neighbour links; the passes end when no edge flips (Lawson: the flip sequence terminates on the constrained Delaunay
   triangulation of the same points). */
static bool in_circle(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 d){   /* a,b,c counter-clockwise; d strictly inside */
 double adx=a.x-d.x,ady=a.y-d.y,bdx=b.x-d.x,bdy=b.y-d.y,cdx=c.x-d.x,cdy=c.y-d.y;
 double det=(adx*adx+ady*ady)*(bdx*cdy-cdx*bdy)-(bdx*bdx+bdy*bdy)*(adx*cdy-cdx*ady)+(cdx*cdx+cdy*cdy)*(adx*bdy-bdx*ady);
 double scale=(adx*adx+ady*ady)*(fabs(bdx*cdy)+fabs(cdx*bdy))+(bdx*bdx+bdy*bdy)*(fabs(adx*cdy)+fabs(cdx*ady))+(cdx*cdx+cdy*cdy)*(fabs(adx*bdy)+fabs(bdx*ady));
 return det>1e-12*scale;
}
static size_t delaunay_flips(Graded *g){
 size_t flips=0;
 for(unsigned pass=0;pass<256;pass++){size_t changed=0;
  for(size_t t=0;t<g->n;t++)for(unsigned j=0;j<3;j++){
   Tri x=g->t[t];int32_t u=x.nb[j];if(u<0||x.be[j]>=0)continue;
   Tri y=g->t[u];unsigned k=0;uint32_t a=x.v[j],b=x.v[(j+1)%3],c=x.v[(j+2)%3];while(k<3&&!(y.v[k]==b&&y.v[(k+1)%3]==a))k++;if(k==3)continue;
   uint32_t d=y.v[(k+2)%3];LabVec2 *P=g->m->points;
   if(!in_circle(P[a],P[b],P[c],P[d]))continue;
   if(orient(P[a],P[d],P[c])<=0||orient(P[d],P[b],P[c])<=0)continue;   /* not strictly convex: keep */
   int32_t nbc=x.nb[(j+1)%3],nca=x.nb[(j+2)%3],nad=y.nb[(k+1)%3],ndb=y.nb[(k+2)%3];
   int32_t bbc=x.be[(j+1)%3],bca=x.be[(j+2)%3],bad=y.be[(k+1)%3],bdb=y.be[(k+2)%3];
   g->t[t]=(Tri){{a,d,c},{nad,u,nca},{bad,-1,bca}};
   g->t[u]=(Tri){{d,b,c},{ndb,nbc,(int32_t)t},{bdb,bbc,-1}};
   relink(g,nad,u,(int32_t)t);relink(g,nbc,(int32_t)t,u);
   changed++;break;
  }
  flips+=changed;if(!changed)break;}
 return flips;
}
static double target_size(const Graded *g,size_t t,double h,double (*size)(void *user,LabVec2 point),void *user){
 const Tri *x=g->t+t;LabVec2 a=g->m->points[x->v[0]],b=g->m->points[x->v[1]],c=g->m->points[x->v[2]];
 return fmin(h,size(user,(LabVec2){(a.x+b.x+c.x)/3,(a.y+b.y+c.y)/3}));
}
/* ---- Delaunay refinement (Ruppert) on the graded profile (3 Dec 2026) ----
   Start: the constrained Delaunay triangulation of the ear-clipped base (Lawson flips). Then a triangle that is too large for the
   size field, or badly shaped (normalized quality below LAB_PROFILE_SHAPE), gets its circumcentre inserted (split of the triangle
   that contains it, then local Lawson legalization). If the walk to the circumcentre crosses a boundary edge, or the circumcentre
   lies in the diametral circle of a nearby boundary edge, that boundary edge is split instead (at its arc point on a circular
   arc). Triangles whose longest edge is under LAB_PROFILE_FLOOR of the local size are left as they are: that ends the loop at
   small input angles. This replaces the longest-edge bisection of the ear-clipped fan, which kept its slivers (64 % of the
   NAFEMS LE1 profile below 0.3). */
#define LAB_PROFILE_SHAPE .45
#define LAB_PROFILE_FLOOR .15
static void tri_flip(Graded *g,int32_t t,unsigned j,int32_t u,unsigned k){   /* edge j of t = edge k of u, reversed: becomes (c,d) */
 Tri x=g->t[t],y=g->t[u];uint32_t a=x.v[j],b=x.v[(j+1)%3],c=x.v[(j+2)%3],d=y.v[(k+2)%3];
 int32_t nbc=x.nb[(j+1)%3],nca=x.nb[(j+2)%3],nad=y.nb[(k+1)%3],ndb=y.nb[(k+2)%3];
 int32_t bbc=x.be[(j+1)%3],bca=x.be[(j+2)%3],bad=y.be[(k+1)%3],bdb=y.be[(k+2)%3];
 g->t[t]=(Tri){{a,d,c},{nad,u,nca},{bad,-1,bca}};
 g->t[u]=(Tri){{d,b,c},{ndb,nbc,t},{bdb,bbc,-1}};
 relink(g,nad,u,t);relink(g,nbc,t,u);
}
static unsigned shared_edge(const Graded *g,int32_t u,uint32_t a,uint32_t b){unsigned k=0;while(k<3&&!(g->t[u].v[k]==b&&g->t[u].v[(k+1)%3]==a))k++;return k;}
/* Legalize the edges opposite the new point p, recursively (a stack of (triangle, edge opposite p)). */
static bool legalize(Graded *g,uint32_t p,int32_t *stack_t,unsigned *stack_e,size_t top,size_t cap){
 while(top){
  top--;int32_t t=stack_t[top];unsigned j=stack_e[top];Tri x=g->t[t];
  if(x.v[(j+2)%3]!=p)continue;
  int32_t u=x.nb[j];if(u<0||x.be[j]>=0)continue;
  uint32_t a=x.v[j],b=x.v[(j+1)%3];unsigned k=shared_edge(g,u,a,b);if(k==3)continue;
  uint32_t d=g->t[u].v[(k+2)%3];LabVec2 *P=g->m->points;
  if(!in_circle(P[a],P[b],P[p],P[d]))continue;
  if(orient(P[a],P[d],P[p])<=0||orient(P[d],P[b],P[p])<=0)continue;
  tri_flip(g,t,j,u,k);
  if(top+2>cap)return false;
  stack_t[top]=t;stack_e[top++]=0;stack_t[top]=u;stack_e[top++]=0;   /* (a,d) in t and (d,b) in u are now opposite p */
 }
 return true;
}
/* Insert p inside triangle t (three children), then legalize. */
static int32_t insert_inside(Graded *g,int32_t t,LabVec2 p,int32_t *st,unsigned *se,size_t cap){
 int32_t m=new_point(g,p);if(m<0)return -1;int32_t t1=new_tri(g),t2=new_tri(g);if(t1<0||t2<0)return -1;
 Tri x=g->t[t];uint32_t a=x.v[0],b=x.v[1],c=x.v[2];
 g->t[t]=(Tri){{a,b,(uint32_t)m},{x.nb[0],t1,t2},{x.be[0],-1,-1}};
 g->t[t1]=(Tri){{b,c,(uint32_t)m},{x.nb[1],t2,t},{x.be[1],-1,-1}};
 g->t[t2]=(Tri){{c,a,(uint32_t)m},{x.nb[2],t,t1},{x.be[2],-1,-1}};
 relink(g,x.nb[1],t,t1);relink(g,x.nb[2],t,t2);
 st[0]=t;se[0]=0;st[1]=t1;se[1]=0;st[2]=t2;se[2]=0;
 return legalize(g,(uint32_t)m,st,se,3,cap)?m:-1;
}
/* Split boundary edge j of t (its only triangle) at its midpoint or arc point, then legalize. */
static bool split_boundary(Graded *g,int32_t t,unsigned j,int32_t *st,unsigned *se,size_t cap){
 size_t before=g->n;if(!bisect(g,t,j))return false;
 uint32_t m=(uint32_t)(g->m->count-1);int32_t t2=(int32_t)before;
 st[0]=t;se[0]=2;st[1]=t2;se[1]=1;   /* (c,a) of (a,m,c) and (b,c) of (m,b,c) are opposite m */
 return legalize(g,m,st,se,2,cap);
}
static bool circumcentre(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 *o){
 double bx=b.x-a.x,by=b.y-a.y,cx=c.x-a.x,cy=c.y-a.y,d=2*(bx*cy-by*cx);if(!(fabs(d)>0))return false;
 double b2=bx*bx+by*by,c2=cx*cx+cy*cy;o->x=a.x+(cy*b2-by*c2)/d;o->y=a.y+(bx*c2-cx*b2)/d;return isfinite(o->x)&&isfinite(o->y);
}
static bool encroached(const Graded *g,int32_t t,unsigned j,LabVec2 p){   /* p inside the diametral circle of boundary edge j of t */
 LabVec2 a=g->m->points[g->t[t].v[j]],b=g->m->points[g->t[t].v[(j+1)%3]];
 double mx=(a.x+b.x)*.5,my=(a.y+b.y)*.5,r2=.25*((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y));
 return (p.x-mx)*(p.x-mx)+(p.y-my)*(p.y-my)<r2*(1-1e-12);
}
static LabCode ruppert(Graded *g,double h,double (*size)(void *user,LabVec2 point),void *user){
 size_t cap=1<<16;int32_t *st=malloc(cap*sizeof *st);unsigned *se=malloc(cap*sizeof *se);
 size_t qcap=g->n+1024,qn=0;int32_t *queue=malloc(qcap*sizeof *queue);
 if(!st||!se||!queue){free(st);free(se);free(queue);return LAB_OOM;}
 for(size_t i=0;i<g->n;i++)queue[qn++]=(int32_t)i;
 LabCode error=LAB_OK;size_t inserted=0,limit=(size_t)4*LAB_FEM_PROFILE_TRIANGLES;
 while(qn&&!error){
  int32_t t=queue[--qn];if(t<0||(size_t)t>=g->n)continue;
  const Tri *x=g->t+t;LabVec2 a=g->m->points[x->v[0]],b=g->m->points[x->v[1]],c=g->m->points[x->v[2]];
  double target=target_size(g,(size_t)t,h,size,user);unsigned lj=longest(g,(size_t)t);double longest_edge=edge_length(g,x->v[lj],x->v[(lj+1)%3]);
  double q=4*sqrt(3)*triangle_quality(g->m,x->v[0],x->v[1],x->v[2]);
  bool big=longest_edge>target*1.001,ugly=q<LAB_PROFILE_SHAPE&&longest_edge>LAB_PROFILE_FLOOR*target;
  if(!big&&!ugly)continue;
  if(++inserted>limit){error=LAB_EVALUATION;break;}
  LabVec2 o;if(!circumcentre(a,b,c,&o)){continue;}
  size_t before=g->n;bool done=false;
  /* walk from t towards o; a boundary edge in the way is split instead */
  int32_t cur=t;
  for(unsigned steps=0;steps<1000000&&!done&&!error;steps++){
   const Tri *y=g->t+cur;unsigned out=3;
   for(unsigned j=0;j<3;j++){LabVec2 p0=g->m->points[y->v[j]],p1=g->m->points[y->v[(j+1)%3]];if(orient(p0,p1,o)<0){out=j;break;}}
   if(out==3){   /* o is in cur: an encroached boundary edge of cur or of its neighbours is split instead */
    int32_t cand[4]={cur,y->nb[0],y->nb[1],y->nb[2]};bool split=false;
    for(unsigned z=0;z<4&&!split;z++){int32_t w=cand[z];if(w<0)continue;for(unsigned j=0;j<3;j++)if(g->t[w].be[j]>=0&&encroached(g,w,j,o)){if(!split_boundary(g,w,j,st,se,cap))error=LAB_EVALUATION;split=true;break;}}
    if(!split&&!error&&insert_inside(g,cur,o,st,se,cap)<0)error=LAB_EVALUATION;
    done=true;break;
   }
   if(y->be[out]>=0||y->nb[out]<0){if(!split_boundary(g,cur,out,st,se,cap))error=LAB_EVALUATION;done=true;break;}
   cur=y->nb[out];
  }
  if(!done&&!error)continue;
  /* re-check the triangle and every triangle created */
  size_t need=qn+1+(g->n-before)+3;if(need>qcap){size_t c2=2*need;int32_t *v=realloc(queue,c2*sizeof *v);if(!v){error=LAB_OOM;break;}queue=v;qcap=c2;}
  queue[qn++]=t;for(size_t i=before;i<g->n;i++)queue[qn++]=(int32_t)i;
  for(unsigned j=0;j<3;j++)if(g->t[t].nb[j]>=0)queue[qn++]=g->t[t].nb[j];
 }
 free(st);free(se);free(queue);return error;
}
static int cmp_half(const void *x,const void *y){const uint64_t *a=x,*b=y;return a[0]<b[0]?-1:a[0]>b[0];}
LabResult fem_profile_graded(const LabProfile *p,double h,double (*size)(void *user,LabVec2 point),void *user,FemProfile *out){
 LabCode error=profile_base(p,h,out);Graded g={.m=out,.profile=p};uint64_t *half=NULL;
 if(error)goto done;
 g.point_cap=out->count;g.edge_cap=out->edge_count;g.n=g.cap=out->triangle_count;g.t=malloc((g.cap?g.cap:1)*sizeof *g.t);half=malloc((3*g.n+1)*2*sizeof *half);
 if(!g.t||!half){error=LAB_OOM;goto done;}
 for(size_t i=0;i<g.n;i++){   /* counter-clockwise triangles, then neighbours from sorted undirected edges */
  FemTriangle f=out->triangles[i];if(orient(out->points[f.v[0]],out->points[f.v[1]],out->points[f.v[2]])<0){uint32_t s=f.v[1];f.v[1]=f.v[2];f.v[2]=s;}
  g.t[i]=(Tri){{f.v[0],f.v[1],f.v[2]},{-1,-1,-1},{-1,-1,-1}};
  for(unsigned j=0;j<3;j++){uint32_t a=f.v[j],b=f.v[(j+1)%3];half[2*(3*i+j)]=((uint64_t)(a<b?a:b)<<32)|(a<b?b:a);half[2*(3*i+j)+1]=3*i+j;}
 }
 qsort(half,3*g.n,2*sizeof *half,cmp_half);
 for(size_t i=0;i+1<3*g.n;i++)if(half[2*i]==half[2*i+2]){size_t x=half[2*i+1],y=half[2*i+3];g.t[x/3].nb[x%3]=(int32_t)(y/3);g.t[y/3].nb[y%3]=(int32_t)(x/3);i++;}
 for(size_t e=0;e<out->edge_count;e++){   /* the boundary edges: find their half edge */
  uint32_t a=out->edges[e].a,b=out->edges[e].b;uint64_t key=((uint64_t)(a<b?a:b)<<32)|(a<b?b:a);size_t lo=0,hi=3*g.n;
  while(lo<hi){size_t mid=(lo+hi)/2;if(half[2*mid]<key)lo=mid+1;else hi=mid;}
  if(lo>=3*g.n||half[2*lo]!=key){error=LAB_EVALUATION;goto done;}
  size_t x=half[2*lo+1];g.t[x/3].be[x%3]=(int32_t)e;
 }
 if(!error)delaunay_flips(&g);       /* the constrained Delaunay triangulation of the base */
 if(!error)error=ruppert(&g,h,size,user);
 if(!error)delaunay_flips(&g);
 if(!error){   /* back to the plain triangle list */
  FemTriangle *tri=realloc(out->triangles,(g.n?g.n:1)*sizeof *tri);if(!tri)error=LAB_OOM;
  else{out->triangles=tri;out->triangle_count=g.n;for(size_t i=0;i<g.n;i++)memcpy(tri[i].v,g.t[i].v,sizeof tri[i].v);}
 }
done:
 free(g.t);free(half);if(error)fem_profile_free(out);
 return lab_result(error,0,error?"FEM_MESH_FAILED: graded profile triangulation, allocation or size limit":"graded FEM profile");
}
