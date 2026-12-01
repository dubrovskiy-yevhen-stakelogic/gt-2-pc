#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/properties.h"
namespace gt4::game::strobe {
void TextTableRelocate(const GuestRam &ram, uint32_t table, uint32_t address);                 // 00485d68
uint32_t TextTablePage(const GuestRam &ram, uint32_t owner, uint32_t name);                    // 00485f48
uint32_t TextTableLookup(const GuestRam &ram, uint32_t page, uint32_t name);                   // 00485fa0
uint32_t AssetGroupLookupV1(const GuestRam &ram, uint32_t group, uint32_t name);               // 0048f0b8
void AssetGroupRelocate(const GuestRam &ram, uint32_t group, uint32_t address, bool version2); // 0048f008 / 0048f128
uint32_t AssetGroupLookupV2(const GuestRam &ram, uint32_t group, uint32_t name, uint32_t sizeOut); // 0048f1d8
uint32_t AssetGroupLookup(const GuestRam &ram, uint32_t owner, uint32_t name, uint32_t sizeOut);   // 0048f490
bool AssetGroupCompressed(const GuestRam &ram, uint32_t data);                                     // 0048f2e0
struct AssetGroupExternals {
    virtual ~AssetGroupExternals() = default;
    virtual uint32_t AllocateAsset(uint32_t bytes) = 0;                                                    // 00575dc8
    virtual void InflateAsset(uint32_t context, uint32_t destination, uint32_t source, uint32_t mode) = 0; // 00574b18
    virtual void DestroyInflator(uint32_t context, uint32_t mode) = 0;                                     // 00574ba0
};
struct AssetGroupFileExternals {
    virtual ~AssetGroupFileExternals() = default;
    virtual void FreeAsset(uint32_t data) = 0;                                     // 00575da0
    virtual void ReadAssetFile(uint32_t result, uint32_t path, uint32_t mode) = 0; // 004ae230
};
struct AssetGroupVisitor {
    virtual ~AssetGroupVisitor() = default;
    virtual void VisitAsset(uint32_t data) = 0;
};
void AssetGroupFree(const GuestRam &ram, uint32_t owner, AssetGroupFileExternals &ext);                  // 0048f448
void AssetGroupAttach(const GuestRam &ram, uint32_t owner, uint32_t data, AssetGroupFileExternals &ext); // 0048f3c0
void AssetGroupRead(const GuestRam &ram, uint32_t owner, uint32_t path, uint32_t sp,
                    AssetGroupFileExternals &ext); // 0048f320
void AssetGroupVisitTable(const GuestRam &ram, uint32_t group, bool version2,
                          AssetGroupVisitor *visitor);                                 // 0048f4e0 / 0048f548
void AssetGroupVisit(const GuestRam &ram, uint32_t owner, AssetGroupVisitor *visitor); // 0048f5b0
uint32_t AssetGroupLoad(const GuestRam &ram, uint32_t owner, uint32_t name, uint32_t allocatedFlag, uint32_t sizeOut,
                        uint32_t sp, AssetGroupExternals &ext); // 0048f628
void EditTextLocalize(const GuestRam &ram, uint32_t definition, uint32_t callback, uint32_t sp,
                      PropertyExternals &ext); // 00479be8
void AssetLocalize(const GuestRam &ram, uint32_t asset, uint32_t callback, uint32_t sp,
                   PropertyExternals &ext); // 00474130
} // namespace gt4::game::strobe
