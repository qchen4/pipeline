// --------------------------------------------------------------------- //
// For part B, you will need to modify this file.                        //
// You may add any code you need, as long as you correctly implement the //
// three required BPred methods already listed in this file.             //
// --------------------------------------------------------------------- //

// bpred.cpp
// Implements the branch predictor class.

#include "bpred.h"

/**
 * Construct a branch predictor with the given policy.
 * 
 * In part B of the lab, you must implement this constructor.
 * 
 * @param policy the policy this branch predictor should use
 */
BPred::BPred(BPredPolicy policy)
{
    // Initialize core members
    this->policy = policy;
    stat_num_branches = 0;
    stat_num_mispred = 0;
    ghr = 0;
    if (policy == BPRED_GSHARE) {
        pht.assign(PHT_ENTRIES, /*weakly taken*/ 2u);
    }
}

/**
 * Get a prediction for the branch with the given address.
 * 
 * In part B of the lab, you must implement this method.
 * 
 * @param pc the address (program counter) of the branch to predict
 * @return the prediction for whether the branch is taken or not taken
 */
BranchDirection BPred::predict(uint64_t pc)
{
    // TODO: Return a prediction for whether the branch at address pc will be
    // TAKEN or NOT_TAKEN according to this branch predictor's policy.

    // Note that you do not have to handle the BPRED_PERFECT policy here; this
    // function will not be called for that policy.

    switch (policy) {
        case BPRED_ALWAYS_TAKEN:
            return TAKEN;
    
        case BPRED_GSHARE: {
            uint32_t idx = (static_cast<uint32_t>((pc >> 2)) ^ ghr) & PHT_MASK; // use aligned PC bits
            uint8_t ctr = pht[idx];
            return (ctr >= 2) ? TAKEN : NOT_TAKEN;
        }
    
        default:
            // BPRED_PERFECT never calls into this
            return TAKEN;
        }
}


/**
 * Update the branch predictor statistics (stat_num_branches and
 * stat_num_mispred), as well as any other internal state you may need to
 * update in the branch predictor.
 * 
 * In part B of the lab, you must implement this method.
 * 
 * @param pc the address (program counter) of the branch
 * @param prediction the prediction made by the branch predictor
 * @param resolution the actual outcome of the branch
 */
void BPred::update(uint64_t pc, BranchDirection prediction,
                   BranchDirection resolution)
{
    // TODO: Update the stat_num_branches and stat_num_mispred member variables
    // according to the prediction and resolution of the branch.

    // TODO: Update any other internal state you may need to keep track of.

    // Note that you do not have to handle the BPRED_PERFECT policy here; this
    // function will not be called for that policy.
     // Stats
     stat_num_branches++;
     if (prediction != resolution) stat_num_mispred++;
 
     // Update internal state
     switch (policy) {
     case BPRED_ALWAYS_TAKEN:
         // nothing to update
         break;
 
     case BPRED_GSHARE: {
         // Use the *current* GHR (the same used by predict); then update GHR.
         uint32_t idx = (static_cast<uint32_t>((pc >> 2)) ^ ghr) & PHT_MASK;
         uint8_t &ctr = pht[idx];
         if (resolution == TAKEN)  ctr = (ctr < 3) ? (ctr + 1) : ctr;   // sat inc to 3
         else                      ctr = (ctr > 0) ? (ctr - 1) : ctr;   // sat dec to 0
         // Shift in the actual outcome
         ghr = ((ghr << 1) | (uint32_t)(resolution == TAKEN)) & PHT_MASK;
         break;
     }
 
     default:
         break;
     }
}
