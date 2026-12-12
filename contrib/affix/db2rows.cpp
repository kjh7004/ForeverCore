// Prints DB2 records (koKR client files) as column = value lines, using the server's own load info for the layout.
//   db2rows <dbc dir> <Table> <key column or ID> <value>...
// Example: db2rows ./koKR SpellEffect SpellID 2828       db2rows ./koKR ItemXItemEffect ItemID 2862
// Build: see contrib/HANDOFF.md (links libshared and libcommon of a cmake build of this tree).
#include "DB2Store.h"
#include "DB2LoadInfo.h"
#include "DB2Structure.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace
{
    // Read access to the records of any storage (tool only: same object, no extra members).
    struct RawAccess : DB2StorageBase
    {
        char const* At(uint32 id) const { return HasRecord(id) ? _indexTable[id] : nullptr; }
    };

    struct Table { DB2StorageBase* Store; DB2LoadInfo const* Info; };

#define TABLE(entry, file) { #entry, { new DB2Storage<entry##Entry>(file ".db2", &entry##LoadInfo::Instance), &entry##LoadInfo::Instance } }
    std::map<std::string, Table> const Tables =
    {
        TABLE(Item, "Item"), TABLE(ItemSparse, "ItemSparse"), TABLE(ItemEffect, "ItemEffect"), TABLE(ItemXItemEffect, "ItemXItemEffect"),
        TABLE(SpellName, "SpellName"), TABLE(SpellMisc, "SpellMisc"), TABLE(SpellEffect, "SpellEffect"),
        TABLE(SpellEquippedItems, "SpellEquippedItems"), TABLE(SpellCastingRequirements, "SpellCastingRequirements"),
        TABLE(SpellLevels, "SpellLevels"), TABLE(SpellCategories, "SpellCategories"), TABLE(SpellInterrupts, "SpellInterrupts"),
        TABLE(SpellXSpellVisual, "SpellXSpellVisual"), TABLE(SpellAuraOptions, "SpellAuraOptions"), TABLE(SpellCooldowns, "SpellCooldowns"),
        TABLE(SpellTargetRestrictions, "SpellTargetRestrictions"),
    };
#undef TABLE

    char const* Str(char const* s) { return s ? s : ""; }

    // Prints one record; returns the value of 'keyColumn' through 'key'.
    std::string Describe(DB2LoadInfo const* info, char const* record, char const* keyColumn, int64* key)
    {
        std::string out;
        std::size_t offset = 0;
        for (uint32 f = 0; f < info->FieldCount; ++f)
        {
            DB2FieldMeta const& field = info->Fields[f];
            std::string value;
            int64 number = 0;
            switch (field.Type)
            {
                case FT_FLOAT: { float v; memcpy(&v, record + offset, 4); value = std::to_string(v); offset += 4; break; }
                case FT_INT: { int32 v; memcpy(&v, record + offset, 4); number = field.IsSigned ? int64(v) : int64(uint32(v)); value = std::to_string(number); offset += 4; break; }
                case FT_SHORT: { int16 v; memcpy(&v, record + offset, 2); number = field.IsSigned ? int64(v) : int64(uint16(v)); value = std::to_string(number); offset += 2; break; }
                case FT_BYTE: { int8 v; memcpy(&v, record + offset, 1); number = field.IsSigned ? int64(v) : int64(uint8(v)); value = std::to_string(number); offset += 1; break; }
                case FT_LONG: { int64 v; memcpy(&v, record + offset, 8); number = v; value = std::to_string(v); offset += 8; break; }
                case FT_STRING:
                {
                    LocalizedString const* s = reinterpret_cast<LocalizedString const*>(record + offset);
                    value = std::string("'") + Str(s->Str[LOCALE_enUS]) + "' / koKR '" + Str(s->Str[LOCALE_koKR]) + "'";
                    offset += sizeof(LocalizedString);
                    break;
                }
                case FT_STRING_NOT_LOCALIZED:
                {
                    char const* s; memcpy(&s, record + offset, sizeof(char*));
                    value = std::string("'") + Str(s) + "'";
                    offset += sizeof(char*);
                    break;
                }
                default: value = "?"; break;
            }
            if (!strcmp(field.Name, keyColumn))
                *key = number;
            out += std::string("  ") + field.Name + " = " + value + "\n";
        }
        return out;
    }
}

int main(int argc, char** argv)
{
    if (argc < 5)
    {
        fprintf(stderr, "usage: db2rows <dbc dir> <Table> <key column> <value>...\n");
        return 1;
    }
    auto itr = Tables.find(argv[2]);
    if (itr == Tables.end())
    {
        fprintf(stderr, "unknown table %s\n", argv[2]);
        return 1;
    }
    std::set<int64> wanted;
    for (int i = 4; i < argc; ++i)
        wanted.insert(std::stoll(argv[i]));

    Table const& t = itr->second;
    std::string path = std::string(argv[1]) + "/";
    t.Store->Load(path, LOCALE_koKR);
    uint32 shown = 0;
    for (uint32 id = 0; id < t.Store->GetNumRows(); ++id)
    {
        char const* record = static_cast<RawAccess const*>(t.Store)->At(id);
        if (!record)
            continue;
        int64 key = -1;
        std::string text = Describe(t.Info, record, argv[3], &key);
        if (!wanted.count(key))
            continue;
        printf("%s row:\n%s", argv[2], text.c_str());
        ++shown;
    }
    printf("-- %u rows\n", shown);
    return 0;
}
