import shutil
import os
import sys

def main():
    if len(sys.argv) < 2:
        print("[ERROR] Missing LLVM_ROOT argument")
        sys.exit(1)
    
    llvm_root = sys.argv[1]
    libs = [
        'LLVMCore.lib', 'LLVMSupport.lib', 'LLVMDemangle.lib', 
        'LLVMBinaryFormat.lib', 'LLVMAnalysis.lib', 'LLVMTransformUtils.lib', 
        'LLVMTargetParser.lib', 'LLVMRemarks.lib', 'LLVMBitstreamReader.lib'
    ]
    
    build_dir = sys.argv[2] if len(sys.argv) > 2 else 'build'
    if not os.path.exists(build_dir):
        os.makedirs(build_dir)
        
    for lib in libs:
        src = os.path.join(llvm_root, 'lib', lib)
        dst = os.path.join(build_dir, lib)
        
        # Copy file if it doesn't exist
        if not os.path.exists(dst):
            print(f"  Copying {lib} ...")
            shutil.copy(src, dst)
            
        # Strip mismatch pragma from the copy
        with open(dst, 'rb') as f:
            data = f.read()
            
        target = b'/FAILIFMISMATCH:\x22RuntimeLibrary=MT_StaticRelease\x22'
        if target in data:
            print(f"  Stripping mismatch from {lib} ...")
            data = data.replace(target, b' ' * len(target))
            with open(dst, 'wb') as f:
                f.write(data)
                
    print("[SUCCESS] All LLVM static libraries copied and stripped.")

if __name__ == '__main__':
    main()
