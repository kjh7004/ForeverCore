# 개인 서버 커스텀 작업 정리 (kjh7004/ForeverCore, 브랜치 forever-bots)

새 대화에서 이어서 할 때 이 문서를 먼저 읽으세요.

## 환경
- 서버팩: `C:\WoW-Forever-Bots-0.1.41.2` (Karrz WoW Forever Bots 리팩, TrinityCore 포크 + PlayerbotV2)
- 클라이언트 복사본: `C:\WoWForever-Client` (koKR, 빌드 1.60.1.71346, 서버팩은 71309까지 공식 지원 → `config\untested-builds.txt`로 허용)
- 애드온 폴더: `C:\WoWForever-Client\_forever_\Interface\AddOns`
- 서버 설정: `server\worldserver.conf.d\` (사용자 파일은 `zz-9-local.conf`, 설명 한글화됨. 원본은 `*.conf.english`)
- 빌드: GitHub Actions `Windows x64` (이 저장소). 결과 Artifact `TrinityCoreMasterWin64VS2022` 의 `worldserver.exe` 를 서버팩 `server\` 에 교체
- 이 클라이언트는 애드온의 COMBAT_LOG_EVENT_UNFILTERED 등록을 막음(forbidden). 전투 정보는 서버가 애드온 메시지로 보내야 함
- C_Timer 가 없을 수 있음. 한글 입력이 안 될 수 있어 슬래시 명령은 영어 별칭도 둘 것

## 만든 것
1. 강화 (+1~+15): `src/server/scripts/Custom/Refine/custom_refine.cpp`
   - 강화 NPC 9100000 (`.npc add 9100000` 으로 배치), 강화석 9100001~9100003
   - 단계 = 아이템 보너스 리스트 61001~61015 (아이템 레벨 상승 + "+N 강화" 표시), 이름 색 61101~61103
   - 무기 빛 = ITEM_MODIFIER_ENCHANT_ILLUSION_ALL_SPECS
   - SQL: `sql/custom/hotfixes/2026_12_12_00_hotfixes_custom_refine.sql`, `sql/custom/world/2026_12_12_00_world_custom_refine.sql` (서버팩의 같은 폴더에 넣으면 시작할 때 적용)
   - 설정: `contrib/refine/zz-refine.conf` → `worldserver.conf.d` (확률, 실패 규칙, 비용, 색 단계, 빛, 드랍률, 소리. `.reload config`)
2. 타격감 HitFeel: 코어 훅 `g_HitFeelHook` (Unit.cpp SendAttackStateUpdate / SendSpellNonMeleeDamageLog)
   - `src/server/scripts/Custom/HitFeel/custom_hitfeel.cpp`: 자기 자신에게 애드온 귓속말(prefix HITFEEL, "MH/MC/SH/SC/PH/PC") 또는 시스템 줄 "HF~"
   - 애드온 `contrib/hitfeel/HitFeel` (소리 세트 A~D, `/hitfeel set A`, `/hitfeel test`, `/hitfeel debug`, `/hitfeel sfx 20`)
   - 설정 `contrib/hitfeel/zz-hitfeel.conf`
3. ForeverBots 애드온 한글 번역 `Locale_koKR.lua` (592개, toc에 등록) — 서버팩 업데이트 때 빠질 수 있음

## 다음 할 일: 랜덤 옵션 (사용자가 정한 내용)
- 희귀 이상 장비가 월드 드랍될 때 확률로 +1~+10 강화된 채로 나옴 (확률, 단계별 비중 설정 가능)
- 무기: 적중 시 발동 마법 랜덤, 방어구: 착용 효과 랜덤
- 보통 1개, 드물게 2개. 등급 일반/희귀/전설 (전설 예: 우레폭풍 발동 마법, 아주 드묾)
- 무기 종류별로 다른 효과 목록 (지팡이는 주문형, 양손은 기절/방어도 감소 등)
- 강화 NPC에서 골드로 효과 다시 뽑기
- 구현 방향: 효과 = SpellItemEnchantment (기존 것 또는 hotfix 로 새로 만든 COMBAT_SPELL/EQUIP_SPELL/STAT 마법부여),
  붙이는 칸 = PROP_ENCHANTMENT_SLOT_0/1 (빛과 PERM 마법부여는 그대로), 붙이는 시점 = PlayerScript::OnLootItem (봇 제외)
- 데이터: `server\data\dbc\koKR\*.db2` (WDC5). 무기의 "적중 시" 마법은 ItemEffect(TriggerType 2) + ItemXItemEffect 에서 찾기

## 빌드 이력
- 832dcad: 강화 (컴파일 성공, DLL 복사 단계 실패로 Artifact 없음)
- c60c2d3: 강화 + 타격감 (OpenSSL 4 로 링크돼서 서버팩에서 안 켜짐)
- 91a536c: OpenSSL 3.x 고정
- 74305a3: 연속 처치 콤보 추가 (contrib/combo/zz-combo.conf, 서버 폴더에 이미 넣음). 이 빌드의 worldserver.exe 를 쓸 것

## 데이터 분석 결과 (2026-12-12)
- `contrib/affix/db2dump.cpp`: koKR DB2 를 서버 코드(DB2Store)로 읽어 TSV 로 뽑는 도구 (libshared/libdatabase/libcommon 링크)
- `contrib/affix/item_spells.tsv`: 무기·방어구의 아이템 마법 (trigger 2 = 적중 시, 고유 마법 45종), `enchants.tsv`: 마법부여 2221개 (발동형 63개, 스탯형 45개)
- `contrib/affix/affix_pool.tsv`: 고른 후보 목록 (무기 종류·등급별). 서버에서 발동 확률은 enchant EffectPointsMin(%) 를 그대로 씀 (Player.cpp CastItemCombatSpell)
- 이름 문자열의 $k1 같은 토큰은 클라이언트가 바꾸므로, 새 마법부여 이름은 숫자를 직접 적을 것 ("힘 +12")

## 빌드 (2026-12-12 오전)
- c60c2d3 빌드는 OpenSSL 4 로 링크돼서 서버팩(OpenSSL 3 DLL)에서 안 켜짐 → 91a536c 에서 3.x 고정
- 9152ab7: 강화 + 타격감 + 연속 처치 콤보 + 황금 몬스터. 이 빌드의 worldserver.exe (+ openssl_ed25519.dll) 를 쓸 것
- 교체 방법: 다운로드 폴더의 TrinityCoreMasterWin64VS2022.zip 에서 worldserver.exe, openssl_ed25519.dll 을 꺼내 server 폴더에 (원래 파일은 백업)
- 설정 파일은 이미 server\worldserver.conf.d 에 있음: zz-refine.conf, zz-hitfeel.conf, zz-combo.conf, zz-golden.conf
- 주의: 런처는 zz-9-local.conf 를 한글을 못 읽는 방식으로 다시 써서 한글이 깨짐. zz-9 에는 한글을 넣지 말 것 (한글 설명은 zz-9-local-KOREAN-GUIDE.txt)
- PvP 서버로 바꿈: bnetserver.conf Realm.CfgContentSetID = 136, realmlist contentSetId 136 (Set-PvP.cmd), zz-9 GameType = 1

## 사용자가 원하는 다음 시스템 (전부, 설정 파일로 조절 가능하게)
1. 랜덤 옵션 (위 계획) + 월드 드랍 강화 +1~+10 + NPC 골드 재설정
2. 일일 현상금: 매일 정해진 몹 사냥 의뢰, 보상
3. 봇 동료 성장: 함께 싸운 봇이 경험을 쌓아 강해짐
4. 보물 상자: 필드에 가끔 생기는 상자, 랜덤 보상
5. 그 밖에 재미있는 시스템 더 제안해서 넣기

## 타격음 취향 (사용자 피드백)
- 직접 합성한 소리는 전부 별로였음: 처음 저음 = 답답함, 높은 금속음 = 귀여움, 무거운 쇳소리/A~D 세트 = 다 별로
- 원하는 것: 날카롭고 타격감 있는 쇳소리
- 다음 방향: 합성 대신 게임에 원래 있는 실제 녹음 소리(무기 타격·치명타·칼 부딪힘 SoundKit / FileDataID)를 후보로 여러 개 골라,
  애드온에서 /hitfeel 로 번호별로 들어 보고 고르게 하는 "소리 고르기" 기능 만들기. 사용자가 구한 ogg/mp3 를 넣는 방법도 안내

## 2026-12-12 오후 진행 (아직 push 안 함 — 로컬 커밋만. 새 대화라면 아래 내용이 저장소에 없을 수 있음)
- 서버팩 libmysql.dll 을 8.4.13 으로 교체 (빌드가 8.4.13 헤더로 컴파일됨, 원래 파일 libmysql.dll.bak), bnetserver.exe 도 새 빌드 것으로 (원래 .bak)
- 강화 NPC 대화 안 되던 원인: Player::CanSeeGossipOn 이 creature_template_gossip 메뉴 없는 NPC 의 말풍선 플래그를 지움
  → sql/custom/world/2026_12_12_01_world_custom_refine_gossip.sql (gossip_menu 9100000, 서버팩에 넣어 적용 완료)
- 강화 NPC: 규칙을 대화창 안에 표시, 가방 장비도 강화 목록에, 장비 없으면 안내 (위치 = (bag<<8)|slot 를 gossip action 에)
- 엘리트 몬스터 (custom_golden.cpp 안): 3배 크기, 생명력/공격력(UnitScript::OnDamage)/경험치(OnGiveXP) 배율, contrib/elite/zz-elite.conf (서버팩에 넣음)
- 황금 몬스터 기본값: 크기 2배, 골드 2500코퍼 x 레벨 (사용자 서버 설정도 바꿈)
- 랜덤 옵션 완성 (컴파일 검사 통과, 아직 게임 시험 전):
  - contrib/affix/gen_affix.py → sql/custom/hotfixes/2026_12_12_01_hotfixes_custom_affix.sql (SpellItemEnchantment 9171000~, 테이블 해시 0xE05AC589)
    + src/server/scripts/Custom/Affix/custom_affix_data.h
  - custom_affix.cpp: OnLootItem 에서 PROP_ENCHANTMENT_SLOT_0/1 에 옵션, 15% 확률로 +1~+10 강화된 채 드랍, 봇 제외
  - 강화 NPC 장비 화면에 옵션 표시 + 골드로 다시 뽑기. 설정 contrib/affix/zz-affix.conf
  - 확인할 것: 클라이언트 툴팁이 PROP 슬롯 마법부여 이름을 보여 주는지 (안 보이면 채팅/NPC 화면으로는 보임)
- 클라우드 컴파일 검사: cmake -G Ninja -DSCRIPTS=static -DTOOLS=0 후 ninja <스크립트 .o> 만 빌드
- 일일 현상금 완성 (컴파일 검사 통과): Custom/Bounty/custom_bounty.cpp, 캐릭터 DB 테이블 custom_bounty
  (sql/custom/characters/2026_12_12_00_characters_custom_bounty.sql), 설정 contrib/bounty/zz-bounty.conf,
  강화 NPC 첫 화면 "오늘의 현상금 보기"
- 보물 상자 완성 (컴파일 검사 통과): Custom/Treasure/custom_treasure.cpp, 게임오브젝트 9100010
  (sql/custom/world/2026_12_12_02_world_custom_treasure.sql, 2843 상자 모양 복사, goober), 설정 contrib/treasure/zz-treasure.conf
- 봇 동료 성장은 사용자가 뺌
- 전부 push 함 ([skip ci], 빌드 안 함). 빌드는 사용자가 말하면 시작:
  빌드 = 빈 커밋 또는 아무 커밋을 [skip ci] 없이 push → Actions "Windows x64" → Artifact TrinityCoreMasterWin64VS2022
- 빌드 후 설치할 것 (사용자 PC, Claude 가 직접): worldserver.exe 교체 (원래 것 백업),
  sql/custom/hotfixes/2026_12_12_01_hotfixes_custom_affix.sql, sql/custom/world/2026_12_12_02_world_custom_treasure.sql,
  sql/custom/characters/2026_12_12_00_characters_custom_bounty.sql 을 서버팩 같은 폴더에,
  zz-affix.conf, zz-bounty.conf, zz-treasure.conf 를 server/worldserver.conf.d 에 (zz-elite.conf 는 이미 넣음)
- 빌드가 MySQL 8.4.x 가 아닌 헤더로 바뀌면 TCE00011 로 안 켜짐 → 서버팩 libmysql.dll 버전 맞출 것
- 현상금 주기를 설정으로 (Bounty.PeriodHours, 기본 1 = 매시간 정각, 24 = 매일 ResetHour 시). 황금 몬스터 골드 5000코퍼 x 레벨 (사용자 서버 설정도)
- 도감 완성 (컴파일 검사 통과): Custom/Codex/custom_codex.cpp, 캐릭터 DB 테이블 custom_codex
  (sql/custom/characters/2026_12_12_01_characters_custom_codex.sql), 설정 contrib/codex/zz-codex.conf.
  몬스터 3번 처치 = 등록, 초록 이상 무기·방어구 획득 = 등록 (접속 시 가진 장비도), 10종마다 모든 능력치 +1 (TOTAL_VALUE 평면 보정, 접속마다 다시 적용).
  강화 NPC "도감 보기". 빌드 후 설치 목록에 위 SQL 과 zz-codex.conf 추가
- 강화석 오른쪽 클릭 (시험 필요): 새 주문 9100100 = 숫돌 2828 복사 + SpellEquippedItems 없음(모든 아이템 대상) + 즉시 시전.
  hotfix 2026_12_12_02_hotfixes_custom_refine_stone_use.sql (ItemEffect 9100101~3, 강화석 설명), world 2026_12_12_03 (item_script_names → item_refine_stone).
  장비 클릭 = 그 단계 강화석 1개로 강화, 같은 강화석 클릭 = 3개 → 위 등급 1개 합성. NPC 에도 "강화석 합성" 메뉴 (예비).
  강화 규칙: +1~7 하급, +8~12 상급, +13~15 신비한, 각 1개 (사용자 결정). 설정 Refine.Combine.Enable / Count (사용자 PC zz-refine.conf 에 줄 추가 필요)
  안 되면 볼 것: 클라이언트가 강화석을 대상으로 못 고르는지(합성), 아예 사용이 안 되는지(주문 행 누락) → Server.log 의 hotfix 오류
- 클라이언트 DB2 읽기 도구 contrib/affix/db2rows.cpp: ninja shared database 후
  g++ -std=c++20 (src/common, shared, database, game/DataStores, game/Miscellaneous 의 -I 전부, dep/fmt/include, /usr/include/mysql, build/, build/src/common)
  libshared.a libdatabase.a libcommon.a libfmt.a libg3dlib.a libsfmt.a libargon2.a -lmysqlclient -lboost_* -lssl -lcrypto -lz -lbz2
  사용: db2rows <koKR 폴더> SpellEffect SpellID 2828
- 빌드 015733c 설치·동작 확인 (현상금/도감/NPC 메뉴, 강화석 오른쪽 클릭 → 강화 성공).
- 강화석 주문 효과 54 → 3 (DUMMY): 클라이언트가 클래스 제한 없는 마법부여 효과를 "잘못된 대상"으로 막음 (hotfix 2026_12_12_03)
- "+N 강화" 이름 아래 글자(ItemBonus type 4)는 클래식이 안 그림 → type 5 (SUFFIX, 우선순위 -1) "+N" (hotfix 2026_12_12_04)
- 아이템 레벨 100 초과 시 서버 크래시 (ItemDamageOneHand AssertEntry, 클래식 표 1~100): hotfix 2026_12_12_05 로 강화 목록의
  아이템 레벨 줄 끔 + 61301~61345 (아이템 레벨 +k) 목록 새로 만듦. 코드: SetLevel 이 상한(Refine.ItemLevelCap 100) 안에서 61300+k 추가,
  접속 시 강화 장비 다시 맞춤, ItemTemplate::GetArmor/GetTableDPS 에서 표 끝으로 자름 (코어 안전장치). 이 코드는 다음 빌드 필요
- 무기 빛: 환영 수정자(ITEM_MODIFIER_ENCHANT_ILLUSION) 는 포에버 클라이언트가 무시함 (같은 무기와 외형 똑같음) →
  효과 없는 "강화의 빛" 마법부여 9174000+ItemVisual (hotfix 2026_12_12_06, 23개) 을 영구 마법부여 칸에 (비었거나 우리 것일 때만). 다음 빌드 필요
- 이름 "+7 서리수호검" 보라색 확인됨 (type 5 접미사 + 품질 보너스 동작)


## 2026-12-12 저녁: 무기 빛 확정, 봇 랜덤 옵션, 도감 애드온
- 무기 빛 확정(사용자 PC zz-refine.conf): `Refine.Glow = "4:805, 7:26, 9:1743, 11:1901, 13:803"` (은은한 파랑, 냉기 오일, 시험용 보라, 노랑, 불타는 무기). Chance는 원래 값으로 되돌림.
- 클라이언트 무기 빛(ItemVisual)은 23종. 마법부여→빛 대응표는 contrib/affix/enchants.tsv의 visual 열.
- 봇 랜덤 옵션: Affix.Bot.ChancePct(10), Affix.Bot.RefineChancePct(3). 봇에게는 메시지 없음. 빌드 필요.
- 도감 애드온 contrib/codex/ForeverCodex (/도감, 키 설정 > 애드온). 서버 custom_codex.cpp가 prefix FCODEX로 데이터 전송(접속 6초 뒤, "SYNC" 요청, 처치·등록 때). 빌드 필요.
- 강화 NPC 메뉴 글자는 zz-refine.conf의 Refine.Text.* 에서 읽음(빌드 없이 .reload config). "랜덤 옵션 다시 뽑기" → "발동 효과 변경". 빌드 필요.
- 월드 봇 GlobalFill: 레벨을 고르게 퍼뜨리도록 WorldBotSpawner FinishSpawn에서 슬롯 레벨 ±5 안의 풀 봇을 우선(없으면 새로 만들고, 풀이 꽉 차면 가장 가까운 레벨). 빌드 필요.
- 사용자 PC zz-9-local.conf: GlobalFill = 1, Bots.ActiveCap = 2000, World.MinLevel 10 / MaxLevel 60.
- 황금 몬스터: 강화석은 Golden.StoneChancePct 확률, 월드 드랍 장비(전리품 테이블에 있는 착용 시 귀속 무기·방어구, 몹 레벨 -6~+1) Golden.ItemRolls x Golden.ItemChancePct, 등급 비중 Golden.ItemQualityWeights. 받은 장비는 OnPlayerLootItem으로 랜덤 옵션·도감 처리. 빌드 필요.
- 엘리트 몬스터도 같은 월드 드랍(Elite.StoneChancePct/ItemRolls/ItemChancePct/ItemQualityWeights).
- 습격대 1단계(Playerbot.World.Squad.*, contrib/squad/zz-squad.conf): WorldBotSpawner::DriveSquads가 PvP 서버에서 플레이어마다 IntervalMin마다 ChancePct로 상대 진영 풀 봇 2~3명을 로그인시켜 근처에 배치, CustomHooks::GearUpRaider(scripts/Custom/Refine에서 설정)로 장비 강화+랜덤 옵션, 1분마다 AttackPct로 공격/놀리기 결정, Fleet/RaidSquads.h 보드로 idle:raid_squad 규칙(우선순위 706)이 이동·도발·공격. LifeMin 뒤 로그아웃. 디스폰 예외. 새 파일: src/server/game/Scripting/CustomHooks.h. 빌드 필요. 2단계(55+ 공격대, 마을·대도시 습격)는 아직.
- 습격대 개편: 서버 전체에서 IntervalMin마다(최대 MaxActive) 생김. 첫 먹잇감은 PlayerTargetPct로 진짜 플레이어, 아니면 세상 곳곳의 자유 월드 봇. 먹잇감이 죽거나 멀어지면 HuntRadius 안의 다음 적(플레이어든 봇이든)을 찾아 계속 사냥. 공격 확률 AttackPct(플레이어) / BotAttackPct(봇). 알림은 근처 진짜 플레이어에게만. 새 규칙 idle:world_pvp_defend(자유 월드 봇이 60y 안에서 공격당하는 같은 진영을 도움, 705), idle:world_pvp_callout(HP 50% 아래면 외침, 707).
- 직업별 추가 착용(contrib/proficiency/zz-proficiency.conf, scripts/Custom/Proficiency): 접속 때 무기 기술(레벨 최대치)과 숙련을 줌. Player::CanUseItem 갑옷 종류 검사는 갑옷 숙련이 있으면 통과(코어 수정). 도적: 판금·방패 빼고 전부.
- 크래시 수정: Player::RemovePet의 ASSERT(현재 우리 펫 번호 불일치, 봇 사냥꾼이 죽고 부활하며 펫 부르기 할 때)를 오류 로그 + 우리 정보 건너뛰기로 바꿈. 빌드 필요.
- 타이탄의 손아귀: zz-proficiency.conf에 titangrip (SetCanTitanGrip, 양손 도끼/둔기/도검, 패널티 없음). 퀘스트 아이템 드랍 배율 Rate.Drop.Item.Quest(LootStoreItem::Roll, needs_quest, 사용자 PC zz-9-local.conf에 2). 빌드 필요.
- [미해결 2026-12-12 밤] 습격대가 진짜 플레이어(사용자 guid 3038 "데스")를 노린 경우: 봇들은 로그인(Bot logic attached: Walden/Galenia/Omashan)하지만 이후 "[world] placed"도 "abandon"도 로그가 없음 → 배치(DrivePending)가 안 됨. 봇 대상 습격대는 placed 됨(예: 977 → Iwald, Ithilwen). 다음에 pending_이 어디서 지워지는지(드레인/웨이크/다른 패스), SetupDone 여부, PlaceNear 실패 로그를 확인할 것. 참고: zz-squad.conf 변경은 .reload config가 있어야 적용됨(sConfigMgr 재조회일 뿐).
- 해결: 습격대가 플레이어를 노릴 때 배치 안 되던 원인 = PlaceNear의 RaceFitsStartZone(시작 지역엔 그 종족만). 습격대 멤버는 PlaceNear(..., squad=true)로 건너뜀.
- 공격대 습격 2단계(Playerbot.World.Raid.*, contrib/raid/zz-raid.conf): WorldBotSpawner::DriveRaids. 마을 18곳(여관 주인 entry로 위치를 찾음, 대도시 6곳 포함). 55~60레벨 15~30명 로그인 → SetupDone 뒤 마을 90y 밖으로 TeleportTo → 강화 장비 → Squads 보드에 raid=true 링크(idle:raid_squad가 근처 적(경비병 포함) 공격, 없으면 여관으로 진군). DefenseBoard로 그 진영 자유 월드 봇이 DefenseRadius 안이면 idle:town_defense(704)로 모여 싸움. 전 서버 공지(시작·도착·격퇴·철수). 5분의 4가 쓰러지면 격퇴.
- 습격대 수정(2026-12-13): (1) 서 있기만 함 = idle:world_pvp_flag가 PvP 깃발을 끄고 idle:raid_squad가 켜려다 매 틱 return → WantsPvpFlag가 습격대원은 true, raid_squad는 깃발을 요청만 하고 계속 진행. (2) 서버 쪽에서도 UpdatePvP(true,true)로 깃발(칼 커서). (3) 습격대 첫 멤버가 떨어진 자리(Squad.has_land)에 나머지를 TeleportTo해서 같이 옴.
- PvP 서버 자동 깃발 수정: Player::UpdateHostileAreaState가 최신 규칙(분쟁 지역은 전쟁 모드일 때만, 적 땅은 EnemiesPvPFlagged 지역 플래그가 있을 때만)이라 클래식 데이터에선 아무도 자동 깃발이 안 됨. PvP 서버면 분쟁 지역과 상대 진영 땅에서 IsInHostileArea=true.
