// Dumps weapon "chance on hit" spells, armor equip spells and enchantments from the koKR DB2 files, as TSV.
#include "DB2Store.h"
#include "DB2LoadInfo.h"
#include "DB2Structure.h"
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

DB2Storage<ItemEntry> sItem("Item.db2", &ItemLoadInfo::Instance);
DB2Storage<ItemSparseEntry> sSparse("ItemSparse.db2", &ItemSparseLoadInfo::Instance);
DB2Storage<ItemEffectEntry> sEffect("ItemEffect.db2", &ItemEffectLoadInfo::Instance);
DB2Storage<ItemXItemEffectEntry> sXEffect("ItemXItemEffect.db2", &ItemXItemEffectLoadInfo::Instance);
DB2Storage<SpellNameEntry> sSpellName("SpellName.db2", &SpellNameLoadInfo::Instance);
DB2Storage<SpellEffectEntry> sSpellEffect("SpellEffect.db2", &SpellEffectLoadInfo::Instance);
DB2Storage<SpellItemEnchantmentEntry> sEnchant("SpellItemEnchantment.db2", &SpellItemEnchantmentLoadInfo::Instance);

static char const* S(LocalizedString const& s) { char const* k = s[LOCALE_koKR]; return (k && *k) ? k : s[LOCALE_enUS]; }

int main(int argc, char** argv)
{
    std::string path = argc > 1 ? argv[1] : "./";
    for (DB2StorageBase* st : std::initializer_list<DB2StorageBase*>{ &sItem, &sSparse, &sEffect, &sXEffect, &sSpellName, &sSpellEffect, &sEnchant })
        st->Load(path, LOCALE_koKR);

    std::map<uint32, std::vector<SpellEffectEntry const*>> effects;
    for (SpellEffectEntry const* e : sSpellEffect)
        effects[e->SpellID].push_back(e);

    auto spellName = [](int32 id) -> std::string { SpellNameEntry const* n = sSpellName.LookupEntry(id); return n ? S(n->Name) : "?"; };
    auto effectList = [&](int32 id) {
        std::string out;
        for (SpellEffectEntry const* e : effects[id])
            out += std::to_string(e->Effect) + "/" + std::to_string(e->EffectAura) + "/" + std::to_string(int(e->EffectBasePoints)) + "/" + std::to_string(e->EffectTriggerSpell) + " ";
        return out;
    };

    FILE* f = fopen("item_spells.tsv", "w");
    fprintf(f, "item\tname\tclass\tsubclass\tinvtype\tquality\tilvl\treqlvl\ttrigger\tspell\tspellname\teffects\n");
    for (ItemXItemEffectEntry const* x : sXEffect)
    {
        ItemEffectEntry const* ie = sEffect.LookupEntry(x->ItemEffectID);
        ItemEntry const* item = sItem.LookupEntry(x->ItemID);
        ItemSparseEntry const* sp = sSparse.LookupEntry(x->ItemID);
        if (!ie || !item || !sp || (item->ClassID != 2 && item->ClassID != 4))
            continue;
        fprintf(f, "%u\t%s\t%d\t%u\t%d\t%d\t%u\t%d\t%u\t%d\t%s\t%s\n", x->ItemID, S(sp->Display), item->ClassID, item->SubclassID, item->InventoryType,
            sp->OverallQualityID, sp->ItemLevel, sp->RequiredLevel, ie->TriggerType, ie->SpellID, spellName(ie->SpellID).c_str(), effectList(ie->SpellID).c_str());
    }
    fclose(f);

    f = fopen("enchants.tsv", "w");
    fprintf(f, "id\tname\teff1\targ1\tmin1\teff2\targ2\tmin2\teff3\targ3\tmin3\tvisual\tflags\n");
    for (SpellItemEnchantmentEntry const* e : sEnchant)
        fprintf(f, "%u\t%s\t%u\t%u\t%d\t%u\t%u\t%d\t%u\t%u\t%d\t%u\t%d\n", e->ID, S(e->Name), e->Effect[0], e->EffectArg[0], e->EffectPointsMin[0],
            e->Effect[1], e->EffectArg[1], e->EffectPointsMin[1], e->Effect[2], e->EffectArg[2], e->EffectPointsMin[2], e->ItemVisual, e->Flags);
    fclose(f);
    printf("ok items=%u enchants=%u\n", sXEffect.GetNumRows(), sEnchant.GetNumRows());
    return 0;
}
