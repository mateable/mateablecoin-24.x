// Copyright (c) 2023 barrystyle
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef CHAINWORKDB_H
#define CHAINWORKDB_H

#include <arith_uint256.h>
#include <dbwrapper.h>
#include <uint256.h>
#include <validation.h>

class ChainworkDB
{
protected:
    std::unique_ptr<CDBWrapper> db;
    fs::path ldb_path;
    size_t nCacheSize;
    bool fMemory;
    bool fWipe;
    bool initialized;

public:
    ChainworkDB();
    void Initialize(const fs::path& ldb_path, size_t nCacheSize, bool fMemory, bool fWipe);

    // Entries are keyed by block hash. (They used to be keyed by height, so two
    // competing blocks at the same height shared whichever work value was
    // computed first, and nodes that had seen different stale blocks reported
    // different chain work.)
    bool HaveEntry(int height, const uint256& block_hash) const;
    bool GetEntry(int height, const uint256& block_hash, arith_uint256& chainWork) const;
    void WriteEntry(int height, const uint256& block_hash, arith_uint256& chainWork);

    bool IsInitialized() const { return initialized; }
};

extern ChainworkDB chainwork_db;

#endif // CHAINWORKDB_H
