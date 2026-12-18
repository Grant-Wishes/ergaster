/* Test-only translation unit: exercise the production launch error mapper
   without adding an error-injection operation to the public compute API. */
#include "../src/compute/cuda.cu"
#include <cassert>
int main(){LabCompute *c=nullptr;assert(!lab_compute_create(LAB_COMPUTE_CUDA,&c).code);vector_kernel<<<1,2048,0,runtime(c)->stream>>>(0,1,0,nullptr,nullptr);LabComputeStatus s=error(cudaGetLastError(),"deliberately invalid block size");assert(s.code==LAB_COMPUTE_KERNEL_FAILED);assert(!lab_compute_sync(c).code);LabComputeBuffer *b=nullptr;assert(!lab_compute_buffer(c,3,&b).code);assert(!lab_compute_fill(b,42).code);double out[3];assert(!lab_compute_download(b,out,3).code&&out[2]==42);assert(!lab_compute_buffer_destroy(b).code);assert(!lab_compute_destroy(c).code);std::puts("PASS invalid launch mapped to GPU_KERNEL_FAILED; context remains usable and cleans up");}
