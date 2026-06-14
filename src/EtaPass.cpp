#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Plugins/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <cstddef>

#if defined(_WIN32) && !defined(__MINGW32__)
#ifndef __clang__
namespace stdext {
    class exception {};
}
namespace std {
    void (__cdecl* _Raise_handler)(class stdext::exception const &) = nullptr;
    
    struct locale {
        struct id {
            static int _Id_cnt;
        };
    };
    int locale::id::_Id_cnt = 0;

    template<typename T>
    struct ctype {
        static locale::id id;
    };
    template<> locale::id ctype<char>::id;
}
#else
extern "C" {
    void* raise_handler_stub __asm__("?_Raise_handler@std@@3P6AXAEBVexception@stdext@@@ZEA") = nullptr;
    void* ctype_char_id_stub __asm__("?id@?$ctype@D@std@@2V0locale@2@A") = nullptr;
    int id_cnt_stub __asm__("?_Id_cnt@id@locale@std@@0HA") = 0;
}
#endif

extern "C" {

    void* __stdcall __std_remove_1(void* _First, void* _Last, uint8_t _Val) noexcept {
        uint8_t* first = static_cast<uint8_t*>(_First);
        uint8_t* last = static_cast<uint8_t*>(_Last);
        uint8_t* result = first;
        while (first != last) {
            if (*first != _Val) {
                *result = *first;
                ++result;
            }
            ++first;
        }
        return result;
    }

    void* __stdcall __std_remove_8(void* _First, void* _Last, uint64_t _Val) noexcept {
        uint64_t* first = static_cast<uint64_t*>(_First);
        uint64_t* last = static_cast<uint64_t*>(_Last);
        uint64_t* result = first;
        while (first != last) {
            if (*first != _Val) {
                *result = *first;
                ++result;
            }
            ++first;
        }
        return result;
    }

    const void* __stdcall __std_find_end_1(
        const void* _First1, 
        const void* _Last1, 
        const void* _First2, 
        size_t _Count2
    ) noexcept {
        const uint8_t* first1 = static_cast<const uint8_t*>(_First1);
        const uint8_t* last1 = static_cast<const uint8_t*>(_Last1);
        const uint8_t* first2 = static_cast<const uint8_t*>(_First2);
        
        if (_Count2 == 0) return last1;
        
        const uint8_t* match = nullptr;
        while (first1 + _Count2 <= last1) {
            bool found = true;
            for (size_t i = 0; i < _Count2; ++i) {
                if (first1[i] != first2[i]) {
                    found = false;
                    break;
                }
            }
            if (found) {
                match = first1;
            }
            ++first1;
        }
        return match ? match : last1;
    }
}
#endif

using namespace llvm;

namespace {

void findLoopHeadersDFS(BasicBlock *BB, 
                        std::unordered_map<BasicBlock*, int> &state, 
                        std::unordered_set<BasicBlock*> &headers) {
    state[BB] = 1; // visiting
    for (BasicBlock *Succ : successors(BB)) {
        int succState = state[Succ];
        if (succState == 1) {
            headers.insert(Succ);
        } else if (succState == 0) {
            findLoopHeadersDFS(Succ, state, headers);
        }
    }
    state[BB] = 2; // visited
}

std::unordered_set<BasicBlock*> findLoopHeaders(Function &F) {
    std::unordered_set<BasicBlock*> headers;
    if (F.isDeclaration()) return headers;

    std::unordered_map<BasicBlock*, int> state; // 0 = unvisited, 1 = visiting, 2 = visited
    for (BasicBlock &BB : F) {
        state[&BB] = 0;
    }

    for (BasicBlock &BB : F) {
        if (state[&BB] == 0) {
            findLoopHeadersDFS(&BB, state, headers);
        }
    }
    return headers;
}

struct EdgeInfo {
    uint32_t From;
    uint32_t To;
};

bool canReach(uint32_t start, uint32_t target, const std::vector<EdgeInfo> &edges, uint32_t numBlocks) {
    if (start == target) return true;
    std::vector<bool> visited(numBlocks, false);
    std::vector<uint32_t> queue;
    queue.push_back(start);
    visited[start] = true;
    
    while (!queue.empty()) {
        uint32_t curr = queue.back();
        queue.pop_back();
        
        for (const auto &edge : edges) {
            if (edge.From == curr) {
                if (edge.To == target) return true;
                if (!visited[edge.To]) {
                    visited[edge.To] = true;
                    queue.push_back(edge.To);
                }
            }
        }
    }
    return false;
}

uint32_t getConstantTripCount(BasicBlock *BB) {
    Instruction *Term = BB->getTerminator();
    if (auto *BI = dyn_cast<BranchInst>(Term)) {
        if (BI->isConditional()) {
            if (auto *Cmp = dyn_cast<ICmpInst>(BI->getCondition())) {
                Value *Op0 = Cmp->getOperand(0);
                Value *Op1 = Cmp->getOperand(1);
                
                ConstantInt *CI = dyn_cast<ConstantInt>(Op1);
                Value *NonConstantOp = Op0;
                if (!CI) {
                    CI = dyn_cast<ConstantInt>(Op0);
                    NonConstantOp = Op1;
                }
                
                if (CI) {
                    int64_t limit = CI->getSExtValue();
                    
                    // Try to find the induction variable PHI node
                    PHINode *PN = nullptr;
                    Value *V = NonConstantOp;
                    if (auto *Cast = dyn_cast<CastInst>(V)) V = Cast->getOperand(0);
                    if (auto *Phi = dyn_cast<PHINode>(V)) {
                        if (Phi->getParent() == BB) PN = Phi;
                    }
                    
                    int64_t start = 0;
                    if (PN) {
                        for (unsigned i = 0; i < PN->getNumIncomingValues(); ++i) {
                            Value *Incoming = PN->getIncomingValue(i);
                            if (auto *StartCI = dyn_cast<ConstantInt>(Incoming)) {
                                start = StartCI->getSExtValue();
                                break;
                            }
                        }
                    }
                    
                    ICmpInst::Predicate Pred = Cmp->getPredicate();
                    // If we swapped operands, we must invert the predicate
                    if (CI == Op0) {
                        Pred = Cmp->getSwappedPredicate();
                    }
                    
                    int64_t tripCount = 0;
                    if (Pred == ICmpInst::ICMP_SLT || Pred == ICmpInst::ICMP_ULT || Pred == ICmpInst::ICMP_NE) {
                        tripCount = limit - start;
                    } else if (Pred == ICmpInst::ICMP_SLE || Pred == ICmpInst::ICMP_ULE) {
                        tripCount = limit - start + 1;
                    } else if (Pred == ICmpInst::ICMP_SGT || Pred == ICmpInst::ICMP_UGT) {
                        tripCount = start - limit;
                    } else if (Pred == ICmpInst::ICMP_SGE || Pred == ICmpInst::ICMP_UGE) {
                        tripCount = start - limit + 1;
                    }
                    
                    if (tripCount > 0) {
                        return (uint32_t)tripCount;
                    }
                }
            }
        }
    }
    return 0;
}

class EtaPass : public PassInfoMixin<EtaPass> {
public:
    PreservedAnalyses run(Module &M, ModuleAnalysisManager &AM) {
        llvm::errs() << "[EtaPass] Running instrumentation pass on module: " << M.getName() << "\n";

        LLVMContext &Ctx = M.getContext();
        IRBuilder<> Builder(Ctx);

        // Types
        Type *VoidTy = Type::getVoidTy(Ctx);
        Type *Int32Ty = Type::getInt32Ty(Ctx);
        PointerType *Int8PtrTy = PointerType::get(Type::getInt8Ty(Ctx), 0);

        // Runtime library function declarations
        FunctionCallee UpdateEtaFn = M.getOrInsertFunction("update_runtime_eta", VoidTy, Int32Ty);
        FunctionCallee RegisterBlockFn = M.getOrInsertFunction("register_block", VoidTy, Int32Ty, Int8PtrTy, Int32Ty, Int32Ty, Int32Ty);
        FunctionCallee RegisterEdgeFn = M.getOrInsertFunction("register_cfg_edge", VoidTy, Int32Ty, Int32Ty);
        FunctionCallee MarkBackedgeFn = M.getOrInsertFunction("mark_edge_as_backedge", VoidTy, Int32Ty, Int32Ty);

        // 1. Identify blocks to instrument (targeted blocks)
        struct BlockInfo {
            uint32_t Id;
            std::string Name;
            bool IsExit;
            BasicBlock *BB;
            bool IsLoopHeader;
            uint32_t StaticTripCount;
        };

        std::vector<BlockInfo> InstrumentedBlocks;
        std::unordered_map<BasicBlock*, uint32_t> TargetedBlockIds;
        uint32_t BlockIdCounter = 0;

        for (Function &F : M) {
            llvm::errs() << "[EtaPass] F: " << F.getName() << " isDeclaration=" << F.isDeclaration() << "\n";
            if (F.isDeclaration()) continue;

            // Skip system/standard library inlined functions and runtime functions
            std::string name = F.getName().str();
            if (F.hasLinkOnceODRLinkage() || F.hasWeakLinkage() || F.hasAvailableExternallyLinkage()) {
                llvm::errs() << "[EtaPass] Skipping weak/linkonce function: " << name << "\n";
                continue;
            }
            if (name.rfind("_", 0) == 0) { // starts with '_'
                llvm::errs() << "[EtaPass] Skipping reserved/internal function: " << name << "\n";
                continue;
            }
            if (name == "printf" || name == "fprintf" || name == "sprintf" || name == "snprintf" ||
                name == "vprintf" || name == "vfprintf" || name == "vsprintf" || name == "vsnprintf" ||
                name == "update_runtime_eta" || name == "register_block" || name == "register_cfg_edge" ||
                name == "print_runtime_summary" || name == "initialize_probabilities" || name == "register_exit_handler") {
                llvm::errs() << "[EtaPass] Skipping runtime/stdio function: " << name << "\n";
                continue;
            }

            llvm::errs() << "[EtaPass] Analyzing function: " << F.getName() << "\n";
            llvm::errs() << "[EtaPass] Identifying loop headers using DFS...\n";
            std::unordered_set<BasicBlock*> loopHeaders = findLoopHeaders(F);
            llvm::errs() << "[EtaPass] DFS loop header detection complete. Found " << loopHeaders.size() << " loop headers.\n";
            bool isFirstBlock = true;

            for (BasicBlock &BB : F) {
                bool isLoopHeader = loopHeaders.count(&BB) > 0;
                bool isExitBlock = false;

                // Check terminator and exit calls
                Instruction *Term = BB.getTerminator();
                if (isa<ReturnInst>(Term) && F.getName() == "main") {
                    isExitBlock = true;
                }

                for (Instruction &I : BB) {
                    // Check for exit() calls
                    if (auto *Call = dyn_cast<CallBase>(&I)) {
                        Function *Callee = Call->getCalledFunction();
                        if (Callee && Callee->getName() == "exit") {
                            isExitBlock = true;
                        }
                    }
                }

                bool shouldInstrument = true; // Instrument all basic blocks for complete CFG tracking
                isFirstBlock = false;

                if (shouldInstrument) {
                    uint32_t blockId = BlockIdCounter++;
                    
                    unsigned Line = 0;
                    if (isExitBlock) {
                        for (Instruction &I : BB) {
                            if (isa<ReturnInst>(&I) && F.getName() == "main") {
                                const DebugLoc &DL = I.getDebugLoc();
                                if (DL) {
                                    Line = DL.getLine();
                                }
                            }
                            if (auto *Call = dyn_cast<CallBase>(&I)) {
                                Function *Callee = Call->getCalledFunction();
                                if (Callee && Callee->getName() == "exit") {
                                    const DebugLoc &DL = I.getDebugLoc();
                                    if (DL) {
                                        Line = DL.getLine();
                                    }
                                }
                            }
                        }
                    }
                    if (Line == 0) {
                        for (Instruction &I : BB) {
                            const DebugLoc &DL = I.getDebugLoc();
                            if (DL) {
                                Line = DL.getLine();
                                break;
                            }
                        }
                    }
                    
                    std::string blockName = F.getName().str() + " (B" + std::to_string(blockId) + ")";
                    if (Line > 0) {
                        blockName += " [L:" + std::to_string(Line) + "]";
                    }
                    
                    uint32_t staticTripCount = isLoopHeader ? getConstantTripCount(&BB) : 0;
                    if (staticTripCount > 0) {
                        llvm::errs() << "    [Pass] Found static trip count: " << staticTripCount << " for block: " << blockName << "\n";
                    }
                    InstrumentedBlocks.push_back({blockId, blockName, isExitBlock, &BB, isLoopHeader, staticTripCount});
                    TargetedBlockIds[&BB] = blockId;
                }
            }
        }

        // 2. Discover CFG edges between instrumented blocks
        llvm::errs() << "[EtaPass] Discovering CFG edges...\n";
        std::vector<EdgeInfo> CFGEdges;

        for (const auto &info : InstrumentedBlocks) {
            llvm::errs() << "  Discovering edges from Block " << info.Id << " (" << info.Name << ")\n";
            std::unordered_set<BasicBlock*> visited;
            std::vector<BasicBlock*> queue;

            for (BasicBlock *Succ : successors(info.BB)) {
                queue.push_back(Succ);
            }

            while (!queue.empty()) {
                BasicBlock *Curr = queue.back();
                queue.pop_back();

                if (visited.count(Curr)) continue;
                visited.insert(Curr);

                auto it = TargetedBlockIds.find(Curr);
                if (it != TargetedBlockIds.end()) {
                    llvm::errs() << "    Found edge to Block " << it->second << "\n";
                    CFGEdges.push_back({info.Id, it->second});
                } else {
                    for (BasicBlock *Succ : successors(Curr)) {
                        queue.push_back(Succ);
                    }
                }
            }
        }


        // 3. Inject telemetry instrumentation
        llvm::errs() << "[EtaPass] Injecting telemetry instrumentation...\n";
        for (const auto &info : InstrumentedBlocks) {
            llvm::errs() << "  Instrumenting Block " << info.Id << " (" << info.Name << ", LoopHeader: " << info.IsLoopHeader << ")\n";
            if (info.BB) {
                llvm::errs() << "    Block contents:\n";
                info.BB->print(llvm::errs());
            } else {
                llvm::errs() << "    BB is NULL!\n";
            }
            llvm::errs() << "    Getting insertion point...\n";
            Instruction *InsertPt = info.BB->getTerminator();
            llvm::errs() << "    Creating CallInst directly...\n";
            CallInst *Call = CallInst::Create(UpdateEtaFn, {ConstantInt::get(Int32Ty, info.Id)}, "", InsertPt);
            llvm::errs() << "    Telemetry call created successfully.\n";
        }

        // 4. Inject module startup constructor to register the CFG
        llvm::errs() << "[EtaPass] Injecting module startup constructor...\n";
        if (!InstrumentedBlocks.empty()) {
            Function *InitFn = Function::Create(
                FunctionType::get(VoidTy, false),
                GlobalValue::InternalLinkage,
                "eta_pass_init",
                &M
            );
            BasicBlock *InitBB = BasicBlock::Create(Ctx, "entry", InitFn);
            IRBuilder<> InitBuilder(InitBB);

            // Register source file name
            FunctionCallee RegisterSourceFileFn = M.getOrInsertFunction("register_source_file", VoidTy, Int8PtrTy);
            Value *SourceFileVal = InitBuilder.CreateGlobalStringPtr(M.getSourceFileName());
            InitBuilder.CreateCall(RegisterSourceFileFn, {SourceFileVal});

            // Register blocks
            for (const auto &info : InstrumentedBlocks) {
                Value *NameVal = InitBuilder.CreateGlobalStringPtr(info.Name);
                Value *IdVal = ConstantInt::get(Int32Ty, info.Id);
                Value *ExitVal = ConstantInt::get(Int32Ty, info.IsExit ? 1 : 0);
                Value *LoopVal = ConstantInt::get(Int32Ty, info.IsLoopHeader ? 1 : 0);
                Value *TripVal = ConstantInt::get(Int32Ty, info.StaticTripCount);
                InitBuilder.CreateCall(RegisterBlockFn, {IdVal, NameVal, ExitVal, LoopVal, TripVal});
            }

            // Register CFG edges and register back-edges
            for (const auto &edge : CFGEdges) {
                Value *FromVal = ConstantInt::get(Int32Ty, edge.From);
                Value *ToVal = ConstantInt::get(Int32Ty, edge.To);
                InitBuilder.CreateCall(RegisterEdgeFn, {FromVal, ToVal});

                // Check if target is a loop header and is reachable from source (back-edge)
                bool isToLoopHeader = false;
                for (const auto &b : InstrumentedBlocks) {
                    if (b.Id == edge.To && b.IsLoopHeader) {
                        isToLoopHeader = true;
                        break;
                    }
                }
                if (isToLoopHeader && canReach(edge.To, edge.From, CFGEdges, BlockIdCounter)) {
                    llvm::errs() << "  [Back-edge Detected] Block " << edge.From << " -> " << edge.To << "\n";
                    InitBuilder.CreateCall(MarkBackedgeFn, {FromVal, ToVal});
                }
            }

            InitBuilder.CreateRetVoid();
            appendToGlobalCtors(M, InitFn, 65535);
        }
        llvm::errs() << "[EtaPass] Pass run successfully completed on module: " << M.getName() << "\n";

        return PreservedAnalyses::none();
    }
};

} // namespace

extern "C" ::llvm::PassPluginLibraryInfo llvmGetPassPluginInfo() {
    return {
        LLVM_PLUGIN_API_VERSION,
        "EtaPass",
        "22.0.0",
        [](PassBuilder &PB) {
            PB.registerPipelineStartEPCallback(
                [](ModulePassManager &MPM, OptimizationLevel Level) {
                    MPM.addPass(EtaPass());
                });
            PB.registerPipelineParsingCallback(
                [](StringRef Name, ModulePassManager &MPM,
                   ArrayRef<PassBuilder::PipelineElement>) {
                    if (Name == "eta-pass") {
                        MPM.addPass(EtaPass());
                        return true;
                    }
                    return false;
                });
        }
    };
}
