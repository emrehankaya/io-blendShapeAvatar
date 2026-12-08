// The app's memory as iOS counts it against the app (phys_footprint), in MB: the measure the Filament app's -perf prints.
#import <mach/mach.h>
extern "C" double BenchFootprintMB() {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    kern_return_t ok = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t) &info, &count);
    return ok == KERN_SUCCESS ? info.phys_footprint / 1048576.0 : 0;
}
