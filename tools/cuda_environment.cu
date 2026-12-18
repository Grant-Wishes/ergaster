/* Development-only runtime capability probe; no model or platform assumptions. */
#include <cuda_runtime.h>
#include <cstdio>
int main(void) {
    int count=0, driver=0, runtime=0;
    cudaError_t error=cudaGetDeviceCount(&count);
    if(error!=cudaSuccess){std::fprintf(stderr,"CUDA discovery: %s\n",cudaGetErrorString(error));return 1;}
    cudaDriverGetVersion(&driver); cudaRuntimeGetVersion(&runtime);
    std::printf("driver_api=%d runtime=%d devices=%d\n",driver,runtime,count);
    for(int i=0;i<count;i++) {
        cudaDeviceProp p{}; error=cudaGetDeviceProperties(&p,i);
        if(error!=cudaSuccess)return 2;
        error=cudaSetDevice(i); if(error!=cudaSuccess)return 3;
        size_t free_bytes=0,total_bytes=0;
        error=cudaMemGetInfo(&free_bytes,&total_bytes);if(error!=cudaSuccess)return 4;
        std::printf("device=%d name=%s compute=%d.%d memory_total=%zu memory_free=%zu multiprocessors=%d\n",i,p.name,p.major,p.minor,total_bytes,free_bytes,p.multiProcessorCount);
        const cudaDeviceAttr attrs[]={cudaDevAttrIntegrated,cudaDevAttrUnifiedAddressing,cudaDevAttrManagedMemory,cudaDevAttrConcurrentManagedAccess,cudaDevAttrPageableMemoryAccess,cudaDevAttrHostNativeAtomicSupported,cudaDevAttrSingleToDoublePrecisionPerfRatio};
        const char *names[]={"integrated","unified_addressing","managed_memory","concurrent_managed_access","pageable_memory_access","host_native_atomics","single_to_double_ratio"};
        for(unsigned j=0;j<sizeof(attrs)/sizeof(attrs[0]);j++){int value=0;error=cudaDeviceGetAttribute(&value,attrs[j],i);if(error!=cudaSuccess)return 5;std::printf("%s=%d\n",names[j],value);}
    }
    return count?0:6;
}
