// --------------------------------------------------------------------- //
// You will need to modify this file.                                    //
// You may add any code you need, as long as you correctly implement the //
// required pipe_cycle_*() functions already listed in this file.        //
// In part B, you will also need to implement pipe_check_bpred().        //
// --------------------------------------------------------------------- //

// pipeline.cpp
// Implements functions to simulate a pipelined processor.

#include "pipeline.h"
#include <cstdlib>
#include <stdio.h>
#include <unistd.h>

// Debug control: print only first N cycles when compiled with -DDEBUG
#ifdef DEBUG
static const unsigned DEBUG_MAX_CYCLES = 300;
#endif

// Forward declarations for helpers used in pipe_cycle_ID
struct PendingWrites;  // already defined above, keep if needed


/**
 * Read a single trace record from the trace file and use it to populate the
 * given fetch_op.
 * 
 * You should not modify this function.
 * 
 * @param p the pipeline whose trace file should be read
 * @param fetch_op the PipelineLatch struct to populate
 */
void pipe_get_fetch_op(Pipeline *p, PipelineLatch *fetch_op)
{
    TraceRec *trace_rec = &fetch_op->trace_rec;
    uint8_t *trace_rec_buf = (uint8_t *)trace_rec;
    size_t bytes_read_total = 0;
    ssize_t bytes_read_last = 0;
    size_t bytes_left = sizeof(*trace_rec);

    // Read a total of sizeof(TraceRec) bytes from the trace file.
    while (bytes_left > 0)
    {
        bytes_read_last = read(p->trace_fd, trace_rec_buf, bytes_left);
        if (bytes_read_last <= 0)
        {
            // EOF or error
            break;
        }

        trace_rec_buf += bytes_read_last;
        bytes_read_total += bytes_read_last;
        bytes_left -= bytes_read_last;
    }

    // Check for error conditions.
    if (bytes_left > 0 || trace_rec->op_type >= NUM_OP_TYPES)
    {
        fetch_op->valid = false;
        p->halt_op_id = p->last_op_id;

        if (p->last_op_id == 0)
        {
            p->halt = true;
        }

        if (bytes_read_last == -1)
        {
            fprintf(stderr, "\n");
            perror("Couldn't read from pipe");
            return;
        }

        if (bytes_read_total == 0)
        {
            // No more trace records to read
            return;
        }

        // Too few bytes read or invalid op_type
        fprintf(stderr, "\n");
        fprintf(stderr, "Error: Invalid trace file\n");
        return;
    }

    // Got a valid trace record!
    fetch_op->valid = true;
    fetch_op->stall = false;
    fetch_op->is_mispred_cbr = false;
    fetch_op->op_id = ++p->last_op_id;
}

/**
 * Allocate and initialize a new pipeline.
 * 
 * You should not need to modify this function.
 * 
 * @param trace_fd the file descriptor from which to read trace records
 * @return a pointer to a newly allocated pipeline
 */
Pipeline *pipe_init(int trace_fd)
{
    printf("\n** PIPELINE IS %d WIDE **\n\n", PIPE_WIDTH);

    // Allocate pipeline.
    Pipeline *p = (Pipeline *)calloc(1, sizeof(Pipeline));

    // Initialize pipeline.
    p->trace_fd = trace_fd;
    p->halt_op_id = (uint64_t)(-1) - 3;

    // Allocate and initialize a branch predictor if needed.
    if (BPRED_POLICY != BPRED_PERFECT)
    {
        p->b_pred = new BPred(BPRED_POLICY);
    }

    return p;
}

/**
 * Print out the state of the pipeline latches for debugging purposes.
 * 
 * You may use this function to help debug your pipeline implementation, but
 * please remove calls to this function before submitting the lab.
 * 
 * @param p the pipeline
 */
void pipe_print_state(Pipeline *p)
{
    printf("\n");
    // Print table header
    for (uint8_t latch_type = 0; latch_type < NUM_LATCH_TYPES; latch_type++)
    {
        switch (latch_type)
        {
        case IF_LATCH:
            printf(" IF:    ");
            break;
        case ID_LATCH:
            printf(" ID:    ");
            break;
        case EX_LATCH:
            printf(" EX:    ");
            break;
        case MA_LATCH:
            printf(" MA:    ");
            break;
        default:
            printf(" ------ ");
        }
    }
    printf("\n");

    // Print row for each lane in pipeline width
    for (uint8_t i = 0; i < PIPE_WIDTH; i++)
    {
        for (uint8_t latch_type = 0; latch_type < NUM_LATCH_TYPES;
             latch_type++)
        {
            if (p->pipe_latch[latch_type][i].valid)
            {
                printf(" %6lu ",
                       (unsigned long)p->pipe_latch[latch_type][i].op_id);
            }
            else
            {
                printf(" ------ ");
            }
        }
        printf("\n");
    }
    for (uint8_t i = 0; i < PIPE_WIDTH; i++)
    {
        for (uint8_t latch_type = 0; latch_type < NUM_LATCH_TYPES;
             latch_type++)
        {
            if (p->pipe_latch[latch_type][i].valid)
            {
                int dest = (p->pipe_latch[latch_type][i].trace_rec.dest_needed) ? 
                        p->pipe_latch[latch_type][i].trace_rec.dest_reg : -1;
                int src1 = (p->pipe_latch[latch_type][i].trace_rec.src1_needed) ? 
                        p->pipe_latch[latch_type][i].trace_rec.src1_reg : -1;
                int src2 = (p->pipe_latch[latch_type][i].trace_rec.src2_needed) ? 
                        p->pipe_latch[latch_type][i].trace_rec.src2_reg : -1;
                int cc_read = p->pipe_latch[latch_type][i].trace_rec.cc_read;
                int cc_write = p->pipe_latch[latch_type][i].trace_rec.cc_write;
                int br_dir = p->pipe_latch[latch_type][i].trace_rec.br_dir;

                const char *op_type;
                if (p->pipe_latch[latch_type][i].trace_rec.op_type == OP_ALU)
                    op_type = "ALU";
                else if (p->pipe_latch[latch_type][i].trace_rec.op_type == OP_LD)
                    op_type = "LD";
                else if (p->pipe_latch[latch_type][i].trace_rec.op_type == OP_ST)
                    op_type = "ST";
                else if (p->pipe_latch[latch_type][i].trace_rec.op_type == OP_CBR)
                    op_type = "BR";
                else
                    op_type = "OTHER";

                printf("(%lu : %s) dest: %d, src1: %d, src2: %d , ccread: %d, ccwrite: %d, br_dir: %d\n",
                       (unsigned long)p->pipe_latch[latch_type][i].op_id,
                       op_type,
                       dest,
                       src1,
                       src2,
                       cc_read,
                       cc_write,
                       br_dir);
            }
            else
            {
                printf(" ------ \n");
            }
        }
        printf("\n");
    }
}

/**
 * Simulate one cycle of all stages of a pipeline.
 * 
 * You should not need to modify this function except for debugging purposes.
 * If you add code to print debug output in this function, remove it or comment
 * it out before you submit the lab.
 * 
 * @param p the pipeline to simulate
 */
void pipe_cycle(Pipeline *p)
{
    p->stat_num_cycle++;

    #ifdef DEBUG
        bool dbg = (p->stat_num_cycle <= DEBUG_MAX_CYCLES);
        if (dbg)
        {
            printf("\n--------------------------------------------\n");
            printf("C%lu retired=%lu\n",
                (unsigned long)p->stat_num_cycle,
                (unsigned long)p->stat_retired_inst);
            for (int st = IF_LATCH; st <= MA_LATCH; ++st)
            {
                const char* n = (st==IF_LATCH)?"IF":(st==ID_LATCH)?"ID":(st==EX_LATCH)?"EX":"MA";
                printf("  %s:", n);
                for (unsigned i = 0; i < PIPE_WIDTH; i++)
                {
                    const auto &x = p->pipe_latch[st][i];
                    printf(" [%c id=%lu%s]", x.valid?'V':'-',
                            (unsigned long)x.op_id, x.stall?":S":"");
                }
                printf("\n");
            }
        }
    #endif

    // In hardware, all pipeline stages execute in parallel, and each pipeline
    // latch is populated at the start of the next clock cycle.

    // In our simulator, we simulate the pipeline stages one at a time in
    // reverse order, from the Write Back stage (WB) to the Fetch stage (IF).
    // We do this so that each stage can read from the latch before it and
    // write to the latch after it without needing to "double-buffer" the
    // latches.

    // Additionally, it means that earlier pipeline stages can know about
    // stalls triggered in later pipeline stages in the same cycle, as would be
    // the case with hardware stall signals asserted by combinational logic.

    pipe_cycle_WB(p);
    pipe_cycle_MA(p);
    pipe_cycle_EX(p);
    pipe_cycle_ID(p);
    pipe_cycle_IF(p);

    // Compile with "make debug" to have this show!
    #ifdef DEBUG
        pipe_print_state(p);
    #endif
}

/**
 * Simulate one cycle of the Write Back stage (WB) of a pipeline.
 * 
 * Some skeleton code has been provided for you. You must implement anything
 * else you need for the pipeline simulation to work properly.
 * 
 * @param p the pipeline to simulate
 */
void pipe_cycle_WB(Pipeline *p)
{
    for (unsigned int i = 0; i < PIPE_WIDTH; i++)
    {
        if (p->pipe_latch[MA_LATCH][i].valid)
        {
            p->stat_retired_inst++;
            // clear mispredict stall when the mispredicted branch commits
            if (p->pipe_latch[MA_LATCH][i].is_mispred_cbr) {
                p->fetch_cbr_stall = false;
                #ifdef DEBUG
                if (p->stat_num_cycle <= DEBUG_MAX_CYCLES)
                {
                    printf("  WB: mispred branch committed; cleared fetch stall (op=%lu)\n",
                           (unsigned long)p->pipe_latch[MA_LATCH][i].op_id);
                }
                #endif
            }

            if (p->pipe_latch[MA_LATCH][i].op_id >= p->halt_op_id)
            {
                // Halt the pipeline if we've reached the end of the trace.
                p->halt = true;
            }
        }
    }
}

/**
 * Simulate one cycle of the Memory Access stage (MA) of a pipeline.
 * 
 * Some skeleton code has been provided for you. You must implement anything
 * else you need for the pipeline simulation to work properly.
 * 
 * @param p the pipeline to simulate
 */
void pipe_cycle_MA(Pipeline *p)
{
    for (unsigned int i = 0; i < PIPE_WIDTH; i++)
    {
        // Copy each instruction from the EX latch to the MA latch.
        p->pipe_latch[MA_LATCH][i] = p->pipe_latch[EX_LATCH][i];
        // Clear the EX latch after copying
        p->pipe_latch[EX_LATCH][i].valid = false;
    }
}

/**
 * Simulate one cycle of the Execute stage (EX) of a pipeline.
 * 
 * Some skeleton code has been provided for you. You must implement anything
 * else you need for the pipeline simulation to work properly.
 * 
 * @param p the pipeline to simulate
 */
void pipe_cycle_EX(Pipeline *p)
{
    for (unsigned int i = 0; i < PIPE_WIDTH; i++)
    {
        // Copy each instruction from the ID latch to the EX latch.
        p->pipe_latch[EX_LATCH][i] = p->pipe_latch[ID_LATCH][i];
        // Clear the ID latch after copying
         p->pipe_latch[ID_LATCH][i].valid = false; 
    }
}

/**
 * Simulate one cycle of the Instruction Decode stage (ID) of a pipeline.
 * 
 * Some skeleton code has been provided for you. You must implement anything
 * else you need for the pipeline simulation to work properly.
 * 
 * @param p the pipeline to simulate
 */
// Define PendingWrites struct
struct PendingWrites { 
    bool cc = false; 
    int regs[MAX_PIPE_WIDTH]; 
    int n = 0; 
};

bool raw_hazard_no_fwd(Pipeline* p, const PipelineLatch& cand) {
    if (!cand.valid) return false;
    const bool need_cc = cand.trace_rec.cc_read;
    const bool need_r1 = cand.trace_rec.src1_needed;
    const bool need_r2 = cand.trace_rec.src2_needed;
    const int r1 = need_r1 ? cand.trace_rec.src1_reg : -1;
    const int r2 = need_r2 ? cand.trace_rec.src2_reg : -1;

    auto dep_on = [&](const PipelineLatch& older, bool& reg_dep, bool& cc_dep) {
        reg_dep = cc_dep = false;
        if (!older.valid) return false;
        bool wreg = older.trace_rec.dest_needed;
        int d = wreg ? older.trace_rec.dest_reg : -1;
        reg_dep = wreg && ((need_r1 && r1 == d) || (need_r2 && r2 == d));
        cc_dep = need_cc && older.trace_rec.cc_write;
        return reg_dep || cc_dep;
    };

    // Without forwarding, stall for dependencies in ID and EX stages only.
    // A producer currently in MA will write back before the consumer reads in ID next cycle.
    for (int st = ID_LATCH; st <= EX_LATCH; ++st) {
        for (unsigned lane = 0; lane < PIPE_WIDTH; ++lane) {
            bool rd=false, cd=false;
            const auto& older = p->pipe_latch[st][lane];
            if (dep_on(older, rd, cd)) {
                // Without forwarding, ANY dependency requires a stall
                return true; // hazard → must stall
            }
        }
    }
    return false;
}


void pipe_cycle_ID(Pipeline *p)
{
    //Track what this cycle's accepted lanes will write (older than later lanes)
    PendingWrites pw = {};

    auto adds = [&](const PipelineLatch& x) {
        if (x.trace_rec.dest_needed) pw.regs[pw.n++] = x.trace_rec.dest_reg;
        if (x.trace_rec.cc_write) pw.cc = true;
    };

    for (unsigned i = 0; i < PIPE_WIDTH; ++i)
    {
        const PipelineLatch& cand = p->pipe_latch[IF_LATCH][i];

        // Default: do not clobber ID[i] until we decide it's safe
        bool hazard = false;

        if (cand.valid) {
            if (!ENABLE_MEM_FWD && !ENABLE_EXE_FWD) {
                if (raw_hazard_no_fwd(p, cand)) hazard = true;
            }   else {
                // 1) Check RAW/CC hazards vs older ops in ID/EX/MA (with forwarding) 
                if (raw_hazard_with_fwd(p, cand)) hazard = true;
            }
            // 2) Also check vs older lanes accepted earlier this same cycle
            if (!hazard && hazard_vs_pending(cand, pw)) hazard = true;
        }

        if (hazard) {
            // Stall IF lane; keep current ID[i] (don't advance it)
            p->pipe_latch[IF_LATCH][i].stall = true;
            // Don't update ID[i] - keep the current instruction there
        } else {
            // Accept: move IF-> ID and clear stall; update pending writes
            p->pipe_latch[ID_LATCH][i] = cand;
            p->pipe_latch[IF_LATCH][i].stall = false;
            // Clear the IF latch after accepting the instruction
            p->pipe_latch[IF_LATCH][i].valid = false;
            if(cand.valid) adds(cand);
        }
    }
}

static inline bool writes_reg(const PipelineLatch& x, int& d)
{
    if (x.trace_rec.dest_needed) { d = x.trace_rec.dest_reg; return true;}
    d = -1; return false; 
}

// Is the producer "ready enough" for the specific dependency type(s)
// so that we can accept the consumer into ID now without stalling?
// Interpretation: if we accept now (t), the consumer will be in EX at t+1.
// We must ensure the value can be supplied to consumer EX at t+1 (via fwd if enabled).
// Is the producer "ready" so that a consumer accepted to ID now (t)
// will have its operand in EX at t+1 (via fwd if enabled)?
static bool producer_ready_with_fwd(const PipelineLatch& prod,
    LatchType st_now,
    bool need_reg, bool need_cc)
{
    const auto op = prod.trace_rec.op_type;

    auto reg_ready = [&]() -> bool {
        if (!need_reg) return true;

        if (op == OP_LD) {
            // Load data becomes available at end of MEM (MA) stage.
            // If producer is in EX now (t), it will be in MA at t+1 and the
            // data will be ready only at the end of t+1, which is too late for
            // the consumer's EX at t+1. Therefore, must stall.
            if (st_now == EX_LATCH) return false;
            // If producer is already in MA now (t), the data will be written
            // back before ID reads, so consumer can proceed regardless of
            // forwarding flags.
            if (st_now == MA_LATCH) return true;
            return false; // producer in ID now -> not ready by t+1 EX
        } else {
            // ALU/OTHER: result available end of EX.
            // Ready iff producer is in EX now and EX-fwd enabled,
            // or in MA now and MEM-fwd enabled.
            if (st_now == EX_LATCH) return ENABLE_EXE_FWD;
            if (st_now == MA_LATCH) return ENABLE_MEM_FWD;
            return false; // ID now => not ready next cycle
        }
    };

    auto cc_ready = [&]() -> bool {
        if (!need_cc) return true;
        if (!prod.trace_rec.cc_write) return true;

        if (op == OP_LD) {
            // Treat CC readiness like data readiness for loads
            if (st_now == EX_LATCH) return false;
            if (st_now == MA_LATCH) return ENABLE_MEM_FWD;
            return false;
        } else {
            if (st_now == EX_LATCH) return ENABLE_EXE_FWD;
            if (st_now == MA_LATCH) return ENABLE_MEM_FWD;
            return false;
        }
    };

    return reg_ready() && cc_ready();
}





bool raw_hazard_with_fwd(Pipeline* p, const PipelineLatch& cand) 
{
    if (!cand.valid) return false;
    const bool need_cc = cand.trace_rec.cc_read;
    const bool need_r1 = cand.trace_rec.src1_needed;
    const bool need_r2 = cand.trace_rec.src2_needed;
    const int r1 = need_r1 ? cand.trace_rec.src1_reg : -1;
    const int r2 = need_r2 ? cand.trace_rec.src2_reg : -1;

    auto dep_on = [&](const PipelineLatch& older, bool& reg_dep, bool&cc_dep) -> bool 
    {
        reg_dep = false; cc_dep = false;
        if (!older.valid) return false;
        int d; bool wreg = (older.trace_rec.dest_needed ? (d = older.trace_rec.dest_reg, true) : false);
        reg_dep = (wreg) && ((need_r1 && r1 == d) || (need_r2 && r2 == d));
        cc_dep = need_cc && older.trace_rec.cc_write;
        return reg_dep || cc_dep;
    };

    for (int st = ID_LATCH; st <= MA_LATCH; ++st) 
    {
        for (unsigned lane = 0; lane < PIPE_WIDTH; ++lane) {
            const auto& older = p->pipe_latch[st][lane];
            bool reg_dep=false, cc_dep=false;
            if (dep_on(older, reg_dep, cc_dep)) {
                // If producer isn't at a stage we forward from, we must stall
                if (!producer_ready_with_fwd(older, (LatchType)st, reg_dep, cc_dep))
                {
                    return true; // must stall
                }  
            }
        }
    }
    return false;
}

bool hazard_vs_pending(const PipelineLatch& cand, const PendingWrites& pw)
{
    if (!cand.valid) return false;
    if (cand.trace_rec.cc_read && pw.cc) return true;
    if (cand.trace_rec.src1_needed) 
    {
        for (int i = 0; i< pw.n; ++i) if (cand.trace_rec.src1_reg == pw.regs[i]) return true;
    }
    if (cand.trace_rec.src2_needed) 
    {
        for (int i = 0; i < pw.n; ++i) if (cand.trace_rec.src2_reg == pw.regs[i]) return true;
    }
    return false;
}





/**
 * Simulate one cycle of the Instruction Fetch stage (IF) of a pipeline.
 * 
 * Some skeleton code has been provided for you. You must implement anything
 * else you need for the pipeline simulation to work properly.
 * 
 * @param p the pipeline to simulate
 */
void pipe_cycle_IF(Pipeline *p)
{
    #ifdef DEBUG
    bool dbg = (p->stat_num_cycle <= DEBUG_MAX_CYCLES);
    #endif
    if (p->fetch_cbr_stall) 
    {
        // inject bubbles; do not fetch in any lane this cycle
        for (unsigned i = 0; i < PIPE_WIDTH; i++) {
            // preserve existing stalled ops if IF[i].stall is set
            if (!p->pipe_latch[IF_LATCH][i].stall) {
                p->pipe_latch[IF_LATCH][i].valid = false;
                #ifdef DEBUG
                if (dbg) printf("  IF: stall bubble lane %u\n", i);
                #endif
            }
        }
        return;
    }
    
    for (unsigned int i = 0; i < PIPE_WIDTH; i++)
    {
        // In pipe_cycle_IF: respect stalls. If IF[i].stall is true, 
        // do not fetch a new op into that lane; just keep the current one. 
        // If not stalled, fetch (using the provided pipe_get_fetch_op). 
        // The skeleton always fetches; add a guard.
        if (p->pipe_latch[IF_LATCH][i].stall)
        {
            // Do not fetch a new op; keep the current one.
            continue;
        }
        else
        {
            // Fetch a new op into this lane.
            PipelineLatch fetch_op;
            pipe_get_fetch_op(p, &fetch_op);

            // Handle branch (mis)prediction.
            if (BPRED_POLICY != BPRED_PERFECT && fetch_op.valid)
            {
                pipe_check_bpred(p, &fetch_op);
            }

            // Copy the instruction to the IF latch. If invalid, inject a bubble.
            p->pipe_latch[IF_LATCH][i] = fetch_op;
            #ifdef DEBUG
            if (dbg) {
                if (fetch_op.valid) printf("  IF: fetch lane %u op=%lu\n", i, (unsigned long)fetch_op.op_id);
                else printf("  IF: bubble lane %u (EOF)\n", i);
            }
            #endif
            
        }
    }
}

/**
 * If the instruction just fetched is a conditional branch, check for a branch
 * misprediction, update the branch predictor, and set appropriate flags in the
 * pipeline.
 * 
 * You must implement this function in part B of the lab.
 * 
 * @param p the pipeline
 * @param fetch_op the pipeline latch containing the operation fetched
 */
void pipe_check_bpred(Pipeline *p, PipelineLatch *fetch_op)
{
    // Only handle conditional branches when a real predictor is enabled
    if (!fetch_op || !fetch_op->valid) return;
    if (fetch_op->trace_rec.op_type != OP_CBR) return;

    // Get prediction and actual outcome
    const uint64_t pc = fetch_op->trace_rec.inst_addr;
    const BranchDirection actual = (BranchDirection)fetch_op->trace_rec.br_dir;
    const BranchDirection pred = p->b_pred ? p->b_pred->predict(pc) : NOT_TAKEN;

    // Mark misprediction on this op
    const bool mispred = (pred != actual);
    fetch_op->is_mispred_cbr = mispred;

    // Update predictor statistics/state immediately
    if (p->b_pred) {
        p->b_pred->update(pc, pred, actual);
    }

    // If mispredicted, request a fetch stall to inject bubbles
    if (mispred) {
        p->fetch_cbr_stall = true;
    }
}
