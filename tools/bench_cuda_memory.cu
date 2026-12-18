/* Development-only ownership/memory comparison, not a scientific solver. */
#include <cuda_runtime.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <algorithm>
#include <cmath>
static void check(cudaError_t s){if(s!=cudaSuccess){std::fprintf(stderr,"%s\n",cudaGetErrorString(s));std::exit(1);}}
__global__ static void axpy(size_t n,const double *x,double *y){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x)y[i]+=.001*x[i];}
int main(){size_t n=4*1024*1024,bytes=n*sizeof(double);std::vector<double> x(n,1),y(n,2);for(unsigned mode=0;mode<3;mode++)for(unsigned repeat=0;repeat<4;repeat++){double *a=nullptr,*b=nullptr;auto start=std::chrono::steady_clock::now();if(!mode){check(cudaMalloc(&a,bytes));check(cudaMalloc(&b,bytes));check(cudaMemcpy(a,x.data(),bytes,cudaMemcpyHostToDevice));check(cudaMemcpy(b,y.data(),bytes,cudaMemcpyHostToDevice));}else {check(cudaMallocManaged(&a,bytes));check(cudaMallocManaged(&b,bytes));std::copy(x.begin(),x.end(),a);std::copy(y.begin(),y.end(),b);if(mode==2){cudaMemLocation location{};location.type=cudaMemLocationTypeDevice;location.id=0;check(cudaMemPrefetchAsync(a,bytes,location,0));check(cudaMemPrefetchAsync(b,bytes,location,0));}}cudaEvent_t begin,end;check(cudaEventCreate(&begin));check(cudaEventCreate(&end));check(cudaEventRecord(begin));for(unsigned k=0;k<100;k++)axpy<<<256,256>>>(n,a,b);check(cudaGetLastError());check(cudaEventRecord(end));check(cudaEventSynchronize(end));float ms;check(cudaEventElapsedTime(&ms,begin,end));std::vector<double> result(n);if(!mode)check(cudaMemcpy(result.data(),b,bytes,cudaMemcpyDeviceToHost));else std::copy(b,b+n,result.begin());double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();double delta=0;for(double value:result)delta=std::max(delta,std::abs(value-2.1));if(delta>1e-12)return 2;check(cudaFree(a));check(cudaFree(b));check(cudaEventDestroy(begin));check(cudaEventDestroy(end));std::printf("memory mode %s repeat %u bytes %zu total_s %.9g device_s %.9g delta %.9g%s\n",mode==0?"explicit":mode==1?"managed":"managed_prefetch",repeat,2*bytes,seconds,ms*.001,delta,repeat==0?" WARMUP":"");}}
