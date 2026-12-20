// Copyright (c) 2023 barrystyle
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chainworkdb.h>

#include <compat/endian.h>

#include <utility>

ChainworkDB::ChainworkDB() : db(nullptr), initialized(false) {}

void ChainworkDB::Initialize(const fs::path& ldb_path, size_t nCacheSize, bool fMemory, bool fWipe)
{
    if (!initialized) {
        this->ldb_path = ldb_path;
        this->nCacheSize = nCacheSize;
        this->fMemory = fMemory;
        this->fWipe = fWipe;
        db = std::make_unique<CDBWrapper>(ldb_path, nCacheSize, fMemory, fWipe, true);
        initialized = true;
    }
}

ChainworkDB chainwork_db;

static constexpr uint8_t DB_BLOCK_WORK{'w'};

// Key = ('w', height as big-endian bytes, block hash). The hash makes every
// block's entry its own; the big-endian height keeps entries in height order on
// disk, so loading the block index (which walks blocks by height) reads the
// cache sequentially instead of seeking for every block.
static std::pair<uint8_t, std::pair<uint32_t, uint256>> WorkKey(int height, const uint256& block_hash)
{
    return {DB_BLOCK_WORK, {htobe32(static_cast<uint32_t>(height)), block_hash}};
}

bool ChainworkDB::HaveEntry(int height, const uint256& block_hash) const {
    if (!initialized) throw std::runtime_error("ChainworkDB not initialized");
    return db->Exists(WorkKey(height, block_hash));
}

bool ChainworkDB::GetEntry(int height, const uint256& block_hash, arith_uint256& chainWork) const {
    if (!initialized) throw std::runtime_error("ChainworkDB not initialized");
    uint256 temp{};
    if (!db->Read(WorkKey(height, block_hash), temp)) return false;
    chainWork = UintToArith256(temp);
    return true;
}

void ChainworkDB::WriteEntry(int height, const uint256& block_hash, arith_uint256& chainWork) {
    if (!initialized) throw std::runtime_error("ChainworkDB not initialized");
    uint256 temp = ArithToUint256(chainWork);
    db->Write(WorkKey(height, block_hash), temp);
}