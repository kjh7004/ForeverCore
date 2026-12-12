-- HitFeel (타격감): plays punchier sounds when your attacks land, and a heavier one on critical hits.
-- Needs the server side (scripts/Custom/HitFeel) of the WoW Forever realm: it tells the add-on of each hit.
-- Sounds live in Interface\AddOns\HitFeel\Sounds. Swap any .ogg there for your own (same file name) to change it.
-- Slash commands: /타격감  or  /hitfeel

local ADDON = "HitFeel"
local SOUND_PATH = "Interface\\AddOns\\HitFeel\\Sounds\\"

local HIT_SOUNDS  = { "hit1.ogg", "hit2.ogg", "hit3.ogg" }
local CRIT_SOUNDS = { "crit1.ogg", "crit2.ogg" }

local DEFAULTS = {
    enabled  = true,   -- whole addon on/off
    melee    = true,   -- auto attacks and ranged auto shots
    spells   = true,   -- damaging spells and abilities
    normal   = true,   -- sound on normal hits (crits always sound while enabled)
    pet      = false,  -- also for your pet's hits
    channel  = "Master",
    gap      = 0.06,   -- seconds: hits closer than this make one sound (dual wield, multi-hit)
    debug    = false,  -- print a line for every hit the addon hears
}

local db
local lastNormal, lastCrit = 0, 0

local function Print(msg)
    DEFAULT_CHAT_FRAME:AddMessage("|cffff8000[타격감]|r " .. msg)
end

local function Play(list)
    local file = SOUND_PATH .. list[math.random(#list)]
    local willPlay = PlaySoundFile(file, db.channel)
    if db.debug or not willPlay then
        if not willPlay then
            Print("|cffff2020소리 파일을 재생하지 못했습니다:|r " .. file)
        end
    end
    return willPlay
end

local function OnHit(critical)
    local now = GetTime()
    if db.debug then
        Print(critical and "치명타 감지" or "타격 감지")
    end
    if critical then
        if now - lastCrit >= db.gap then
            lastCrit, lastNormal = now, now
            Play(CRIT_SOUNDS)
        end
    elseif db.normal and now - lastNormal >= db.gap then
        lastNormal = now
        Play(HIT_SOUNDS)
    end
end

-- This client forbids add-ons the combat log, so the server tells us of each hit instead (scripts/Custom/HitFeel):
-- a hidden add-on whisper under PREFIX, or a system line starting with SYSTEM_MARKER (hidden from chat).
-- Body: <kind><result>, kind M = melee or ranged swing, S = spell, P = pet; result H = hit, C = critical.
local PREFIX = "HITFEEL"
local SYSTEM_MARKER = "HF~"
local IsSecretValue = _G.IsSecret or function() return false end

do
    local reg = C_ChatInfo and C_ChatInfo.RegisterAddonMessagePrefix or RegisterAddonMessagePrefix
    if reg then pcall(reg, PREFIX) end
end

local function OnServerHit(body)
    if type(body) ~= "string" or IsSecretValue(body) then
        return
    end
    local kind, result = body:sub(1, 1), body:sub(2, 2)
    if db.debug then
        Print("서버 신호: " .. body)
    end
    if (kind == "M" and not db.melee) or (kind == "S" and not db.spells) or (kind == "P" and not db.pet) then
        return
    end
    OnHit(result == "C")
end

local frame = CreateFrame("Frame")
frame:RegisterEvent("ADDON_LOADED")
frame:RegisterEvent("CHAT_MSG_ADDON")
frame:RegisterEvent("CHAT_MSG_SYSTEM")
frame:SetScript("OnEvent", function(_, event, arg1, arg2)
    if event == "ADDON_LOADED" and arg1 == ADDON then
        HitFeelDB = HitFeelDB or {}
        for key, value in pairs(DEFAULTS) do
            if HitFeelDB[key] == nil then
                HitFeelDB[key] = value
            end
        end
        db = HitFeelDB
    elseif not db or not db.enabled then
        return
    elseif event == "CHAT_MSG_ADDON" then
        if not IsSecretValue(arg1) and arg1 == PREFIX then
            OnServerHit(arg2)
        end
    elseif event == "CHAT_MSG_SYSTEM" then
        if type(arg1) == "string" and not IsSecretValue(arg1) and arg1:sub(1, #SYSTEM_MARKER) == SYSTEM_MARKER then
            OnServerHit(arg1:sub(#SYSTEM_MARKER + 1))
        end
    end
end)

if ChatFrame_AddMessageEventFilter then
    ChatFrame_AddMessageEventFilter("CHAT_MSG_SYSTEM", function(_, _, msg)
        return type(msg) == "string" and not IsSecretValue(msg) and msg:sub(1, #SYSTEM_MARKER) == SYSTEM_MARKER
    end)
end

local function OnOff(value)
    return value and "|cff00ff00켜짐|r" or "|cffff2020꺼짐|r"
end

local function ShowHelp()
    Print("사용법")
    Print("/타격감 켜기 | 끄기  - 전체 " .. OnOff(db.enabled))
    Print("/타격감 일반  - 일반 타격음 켜고 끄기 " .. OnOff(db.normal) .. " (치명타음은 항상 남)")
    Print("/타격감 평타  - 평타·자동 사격 " .. OnOff(db.melee))
    Print("/타격감 기술  - 공격 기술·주문 " .. OnOff(db.spells))
    Print("/타격감 펫    - 펫 공격 " .. OnOff(db.pet))
    Print("/타격감 테스트 - 일반음과 치명타음 들어 보기")
    Print("/타격감 기본음 0~100 - 게임 원래 효과음 크기 (지금 " .. math.floor(tonumber(GetCVar("Sound_SFXVolume")) * 100 + 0.5) .. ")")
    Print("/타격감 확인  - 때릴 때마다 채팅창에 표시 " .. OnOff(db.debug))
end

SLASH_HITFEEL1 = "/타격감"
SLASH_HITFEEL2 = "/hitfeel"
SlashCmdList["HITFEEL"] = function(msg)
    msg = strtrim(msg or "")
    if msg == "켜기" or msg == "on" then
        db.enabled = true
        Print("전체 " .. OnOff(true))
    elseif msg == "끄기" or msg == "off" then
        db.enabled = false
        Print("전체 " .. OnOff(false))
    elseif msg == "일반" or msg == "normal" then
        db.normal = not db.normal
        Print("일반 타격음 " .. OnOff(db.normal))
    elseif msg == "평타" or msg == "melee" then
        db.melee = not db.melee
        Print("평타·자동 사격 " .. OnOff(db.melee))
    elseif msg == "기술" or msg == "spells" then
        db.spells = not db.spells
        Print("공격 기술·주문 " .. OnOff(db.spells))
    elseif msg == "펫" or msg == "pet" then
        db.pet = not db.pet
        Print("펫 공격 " .. OnOff(db.pet))
    elseif msg:match("^기본음") or msg:match("^sfx") then
        local value = tonumber(msg:match("(%d+)"))
        if value and value >= 0 and value <= 100 then
            SetCVar("Sound_SFXVolume", value / 100)
            Print("게임 원래 효과음 크기를 " .. value .. "(으)로 바꿨습니다. 타격감 소리는 주 음량을 따릅니다.")
        else
            Print("예: /타격감 기본음 20")
        end
    elseif msg == "확인" or msg == "debug" then
        db.debug = not db.debug
        Print("타격 감지 표시 " .. OnOff(db.debug))
    elseif msg == "테스트" or msg == "test" then
        Print("1) 게임 기본 소리 (이게 안 들리면 게임 음량 문제)")
        PlaySound(8960, db.channel)
        Print("2) 타격감 일반음: " .. (Play(HIT_SOUNDS) and "|cff00ff00재생됨|r" or "|cffff2020실패|r"))
        Print("3) 타격감 치명타음: " .. (Play(CRIT_SOUNDS) and "|cff00ff00재생됨|r" or "|cffff2020실패|r"))
        Print("주 음량 " .. math.floor(tonumber(GetCVar("Sound_MasterVolume") or 0) * 100 + 0.5)
            .. ", 소리 켜짐 " .. tostring(GetCVar("Sound_EnableAllSound")) .. ", 효과음 켜짐 " .. tostring(GetCVar("Sound_EnableSFX")))
    else
        ShowHelp()
    end
end
