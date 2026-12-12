-- Forever Codex (도감): draws the server's monster and item books (scripts/Custom/Codex, prefix FCODEX).
-- /도감 opens it; a key can be set under Key Bindings > AddOns. /도감 크기 1.3 makes it larger.

local ADDON = ...
local PREFIX = "FCODEX"
local IsSecretValue = _G.IsSecret or function() return false end
local FONT = STANDARD_TEXT_FONT or "Fonts\\2002.TTF"

BINDING_HEADER_FOREVERCODEX = "Forever 도감"
BINDING_NAME_FOREVERCODEX_TOGGLE = "도감 창 열기 / 닫기"

local db, data
local CLASS_NAME = { [1] = "정예", [2] = "희귀 정예", [3] = "우두머리", [4] = "희귀" }
local CLASS_COLOR = { [1] = "|cffffd100", [2] = "|cffc0c0ff", [3] = "|cffff8000", [4] = "|cffc0c0c0" }

local function Print(msg)
    DEFAULT_CHAT_FRAME:AddMessage("|cff00ccff[도감]|r " .. msg)
end

local function NewData()
    return { kills = 3, monStep = 10, monPer = 1, itemStep = 10, itemPer = 1, bonus = 0, monCount = 0, itemCount = 0,
        monsters = {}, items = {} }
end

local function SplitPlain(text, sep)
    local out, start = {}, 1
    while true do
        local s = string.find(text, sep, start, true)
        if not s then
            out[#out + 1] = string.sub(text, start)
            return out
        end
        out[#out + 1] = string.sub(text, start, s - 1)
        start = s + 1
    end
end

local function ReadMonster(record)
    local f = SplitPlain(record, ",")
    local entry = tonumber(f[1])
    if not entry then return end
    data.monsters[entry] = {
        progress = tonumber(f[2]) or 0,
        registered = f[3] == "1",
        display = tonumber(f[4]) or 0,
        class = tonumber(f[5]) or 0,
        name = f[6] or tostring(entry),
    }
end

-- ---------------------------------------------------------------- item info helpers
local function ItemInfo(entry)
    local get = (C_Item and C_Item.GetItemInfo) or GetItemInfo
    if not get then return end
    local ok, name, _, quality, level, _, _, _, _, equipLoc, icon = pcall(get, entry)
    if ok then return name, quality, level, equipLoc, icon end
end

local function ItemIcon(entry)
    local get = (C_Item and C_Item.GetItemIconByID) or GetItemIcon
    if get then
        local ok, icon = pcall(get, entry)
        if ok and icon then return icon end
    end
    local _, _, _, _, icon = ItemInfo(entry)
    return icon or "Interface\\Icons\\INV_Misc_QuestionMark"
end

local function QualityColor(quality)
    local c = quality and ITEM_QUALITY_COLORS and ITEM_QUALITY_COLORS[quality]
    if c and c.hex then return c.hex end
    return "|cffffffff"
end

-- ---------------------------------------------------------------- window
local UI = {}
local ROWS, ROW_H = 10, 40

local function SetFontSize(fs, size, flags)
    fs:SetFont(FONT, size, flags or "")
end

local function MakeText(parent, size, r, g, b)
    local fs = parent:CreateFontString(nil, "OVERLAY")
    SetFontSize(fs, size)
    fs:SetTextColor(r or 1, g or 1, b or 1)
    fs:SetJustifyH("LEFT")
    return fs
end

local function Backdrop(frame, bgAlpha)
    if not frame.SetBackdrop then
        Mixin(frame, BackdropTemplateMixin)
    end
    frame:SetBackdrop({
        bgFile = "Interface\\ChatFrame\\ChatFrameBackground",
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
        tile = true, tileSize = 16, edgeSize = 14,
        insets = { left = 3, right = 3, top = 3, bottom = 3 },
    })
    frame:SetBackdropColor(0.06, 0.05, 0.04, bgAlpha or 0.95)
    frame:SetBackdropBorderColor(0.85, 0.65, 0.2, 1)
end

local function MakeButton(parent, text, w, h)
    local b = CreateFrame("Button", nil, parent, "BackdropTemplate")
    b:SetSize(w, h)
    Backdrop(b, 0.9)
    b.text = MakeText(b, 16, 1, 0.82, 0)
    b.text:SetPoint("CENTER")
    b.text:SetJustifyH("CENTER")
    b.text:SetText(text)
    b:SetHighlightTexture("Interface\\Buttons\\UI-Common-MouseHilight", "ADD")
    function b:SetActive(on)
        if on then
            self:SetBackdropColor(0.45, 0.28, 0.05, 1)
            self.text:SetTextColor(1, 1, 1)
        else
            self:SetBackdropColor(0.06, 0.05, 0.04, 0.9)
            self.text:SetTextColor(1, 0.82, 0)
        end
    end
    return b
end

local function Build()
    local f = CreateFrame("Frame", "ForeverCodexFrame", UIParent, "BackdropTemplate")
    UI.frame = f
    f:SetSize(940, 760)
    f:SetPoint("CENTER")
    f:SetFrameStrata("HIGH")
    f:SetToplevel(true)
    f:EnableMouse(true)
    f:SetMovable(true)
    f:SetClampedToScreen(true)
    f:RegisterForDrag("LeftButton")
    f:SetScript("OnDragStart", f.StartMoving)
    f:SetScript("OnDragStop", function(self)
        self:StopMovingOrSizing()
        local point, _, rel, x, y = self:GetPoint()
        db.point = { point, rel, x, y }
    end)
    Backdrop(f, 0.96)
    f:Hide()
    tinsert(UISpecialFrames, "ForeverCodexFrame")

    local title = MakeText(f, 26, 1, 0.82, 0)
    title:SetPoint("TOPLEFT", 22, -16)
    title:SetText("Forever 도감")

    local close = CreateFrame("Button", nil, f, "UIPanelCloseButton")
    close:SetPoint("TOPRIGHT", -4, -4)
    close:SetScale(1.3)

    -- tabs
    UI.tabMon = MakeButton(f, "몬스터 도감", 170, 36)
    UI.tabMon:SetPoint("TOPLEFT", 22, -56)
    UI.tabItem = MakeButton(f, "아이템 도감", 170, 36)
    UI.tabItem:SetPoint("LEFT", UI.tabMon, "RIGHT", 8, 0)
    UI.tabMon:SetScript("OnClick", function() UI.book = "monster"; UI.offset = 0; UI.selected = nil; UI.Refresh() end)
    UI.tabItem:SetScript("OnClick", function() UI.book = "item"; UI.offset = 0; UI.selected = nil; UI.Refresh() end)

    -- totals on the right of the tabs
    UI.bonus = MakeText(f, 18, 0.3, 1, 0.3)
    UI.bonus:SetPoint("RIGHT", f, "TOPRIGHT", -24, -74)
    UI.bonus:SetJustifyH("RIGHT")

    -- progress panel
    local prog = CreateFrame("Frame", nil, f, "BackdropTemplate")
    Backdrop(prog, 0.8)
    prog:SetPoint("TOPLEFT", 22, -100)
    prog:SetPoint("TOPRIGHT", -22, -100)
    prog:SetHeight(64)
    UI.progText = MakeText(prog, 17)
    UI.progText:SetPoint("TOPLEFT", 14, -10)
    UI.bar = CreateFrame("StatusBar", nil, prog)
    UI.bar:SetPoint("BOTTOMLEFT", 14, 10)
    UI.bar:SetPoint("BOTTOMRIGHT", -14, 10)
    UI.bar:SetHeight(16)
    UI.bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
    UI.bar:SetStatusBarColor(1, 0.7, 0.1)
    local barBg = UI.bar:CreateTexture(nil, "BACKGROUND")
    barBg:SetAllPoints()
    barBg:SetColorTexture(0, 0, 0, 0.6)
    UI.barText = MakeText(UI.bar, 13)
    UI.barText:SetPoint("CENTER")

    -- search and filters
    local search = CreateFrame("EditBox", nil, f, "InputBoxTemplate")
    UI.search = search
    search:SetSize(260, 30)
    search:SetPoint("TOPLEFT", 30, -196)
    search:SetAutoFocus(false)
    search:SetFont(FONT, 16, "")
    search:SetScript("OnTextChanged", function() UI.offset = 0; UI.Refresh() end)
    search:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    local searchLabel = MakeText(f, 14, 0.7, 0.7, 0.7)
    searchLabel:SetPoint("BOTTOMLEFT", search, "TOPLEFT", -4, 4)
    searchLabel:SetText("이름 검색")

    UI.filters = {}
    local labels = { { "all", "전체" }, { "done", "등록됨" }, { "wip", "진행 중" } }
    local prev
    for _, l in ipairs(labels) do
        local b = MakeButton(f, l[2], 96, 30)
        if prev then b:SetPoint("LEFT", prev, "RIGHT", 6, 0) else b:SetPoint("LEFT", search, "RIGHT", 16, 0) end
        b:SetScript("OnClick", function() UI.filter = l[1]; UI.offset = 0; UI.Refresh() end)
        b.key = l[1]
        UI.filters[#UI.filters + 1] = b
        prev = b
    end

    -- list
    local list = CreateFrame("Frame", nil, f, "BackdropTemplate")
    Backdrop(list, 0.7)
    list:SetPoint("TOPLEFT", 22, -238)
    list:SetSize(520, ROWS * ROW_H + 16)
    list:EnableMouseWheel(true)
    list:SetScript("OnMouseWheel", function(_, delta) UI.Scroll(-delta * 3) end)
    UI.list = list
    UI.rows = {}
    for i = 1, ROWS do
        local row = CreateFrame("Button", nil, list)
        row:SetSize(504, ROW_H - 2)
        row:SetPoint("TOPLEFT", 8, -8 - (i - 1) * ROW_H)
        row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
        row.sel = row:CreateTexture(nil, "BACKGROUND")
        row.sel:SetAllPoints()
        row.sel:SetColorTexture(0.8, 0.55, 0.1, 0.25)
        row.sel:Hide()
        row.icon = row:CreateTexture(nil, "ARTWORK")
        row.icon:SetSize(34, 34)
        row.icon:SetPoint("LEFT", 2, 0)
        row.name = MakeText(row, 17)
        row.name:SetPoint("LEFT", row.icon, "RIGHT", 10, 0)
        row.name:SetWidth(320)
        row.name:SetWordWrap(false)
        row.state = MakeText(row, 16)
        row.state:SetPoint("RIGHT", -8, 0)
        row.state:SetJustifyH("RIGHT")
        row:RegisterForClicks("LeftButtonUp")
        row:SetScript("OnClick", function(self)
            if not self.key then return end
            if UI.book == "item" and IsShiftKeyDown() then
                local _, link = (C_Item and C_Item.GetItemInfo or GetItemInfo)(self.key)
                if link and ChatEdit_InsertLink then ChatEdit_InsertLink(link) end
                return
            end
            UI.selected = self.key
            UI.Refresh()
        end)
        row:SetScript("OnEnter", function(self)
            if UI.book == "item" and self.key then
                GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                if GameTooltip.SetItemByID then GameTooltip:SetItemByID(self.key) else GameTooltip:SetHyperlink("item:" .. self.key) end
                GameTooltip:Show()
            end
        end)
        row:SetScript("OnLeave", function() GameTooltip:Hide() end)
        UI.rows[i] = row
    end

    UI.page = MakeText(f, 14, 0.7, 0.7, 0.7)
    UI.page:SetPoint("TOPLEFT", list, "BOTTOMLEFT", 6, -6)
    local up = MakeButton(f, "▲", 40, 26)
    up:SetPoint("TOPRIGHT", list, "BOTTOMRIGHT", -46, -4)
    up:SetScript("OnClick", function() UI.Scroll(-ROWS) end)
    local down = MakeButton(f, "▼", 40, 26)
    down:SetPoint("TOPRIGHT", list, "BOTTOMRIGHT", 0, -4)
    down:SetScript("OnClick", function() UI.Scroll(ROWS) end)

    -- detail
    local detail = CreateFrame("Frame", nil, f, "BackdropTemplate")
    Backdrop(detail, 0.7)
    detail:SetPoint("TOPLEFT", list, "TOPRIGHT", 12, 0)
    detail:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", -22, 82)
    UI.detail = detail
    UI.model = CreateFrame("PlayerModel", nil, detail)
    UI.model:SetPoint("TOPLEFT", 8, -8)
    UI.model:SetPoint("TOPRIGHT", -8, -8)
    UI.model:SetHeight(270)
    UI.model:EnableMouse(true)
    UI.model.facing = 0
    UI.model:SetScript("OnMouseDown", function(self) self.dragX = GetCursorPosition() end)
    UI.model:SetScript("OnMouseUp", function(self) self.dragX = nil end)
    UI.model:SetScript("OnUpdate", function(self)
        if self.dragX then
            local x = GetCursorPosition()
            self.facing = self.facing + (x - self.dragX) * 0.02
            self.dragX = x
            self:SetFacing(self.facing)
        end
    end)
    UI.bigIcon = detail:CreateTexture(nil, "ARTWORK")
    UI.bigIcon:SetSize(110, 110)
    UI.bigIcon:SetPoint("TOP", 0, -60)
    UI.dName = MakeText(detail, 22)
    UI.dName:SetPoint("TOPLEFT", 16, -290)
    UI.dName:SetPoint("TOPRIGHT", -16, -290)
    UI.dName:SetJustifyH("CENTER")
    UI.dInfo = MakeText(detail, 17, 0.9, 0.9, 0.9)
    UI.dInfo:SetPoint("TOPLEFT", UI.dName, "BOTTOMLEFT", 0, -14)
    UI.dInfo:SetPoint("TOPRIGHT", UI.dName, "BOTTOMRIGHT", 0, -14)
    UI.dInfo:SetJustifyH("CENTER")
    UI.dInfo:SetSpacing(6)

    local hint = MakeText(f, 14, 0.65, 0.65, 0.65)
    hint:SetPoint("BOTTOMLEFT", 24, 20)
    hint:SetPoint("BOTTOMRIGHT", -24, 20)
    hint:SetText("마우스 휠: 목록 넘기기 · 모델 끌기: 돌리기 · Shift+클릭: 아이템 링크 · 단축키: 키 설정 > 애드온 · /도감 크기 1.3")

    UI.book, UI.filter, UI.offset = "monster", "all", 0
end

-- ---------------------------------------------------------------- list contents
local function Filtered()
    local out = {}
    local needle = UI.search and UI.search:GetText() or ""
    needle = needle ~= "" and string.lower(needle) or nil
    if UI.book == "monster" then
        for entry, m in pairs(data.monsters) do
            local keep = UI.filter == "all" or (UI.filter == "done" and m.registered) or (UI.filter == "wip" and not m.registered)
            if keep and (not needle or string.find(string.lower(m.name), needle, 1, true)) then
                out[#out + 1] = { key = entry, name = m.name, m = m }
            end
        end
    else
        for entry in pairs(data.items) do
            local name, quality = ItemInfo(entry)
            local keep = UI.filter ~= "wip"
            if keep and (not needle or (name and string.find(string.lower(name), needle, 1, true))) then
                out[#out + 1] = { key = entry, name = name or ("아이템 " .. entry), quality = quality or 1 }
            end
        end
    end
    table.sort(out, function(a, b)
        if UI.book == "monster" and a.m.registered ~= b.m.registered then return not a.m.registered end
        if UI.book == "item" and a.quality ~= b.quality then return a.quality > b.quality end
        return a.name < b.name
    end)
    return out
end

function UI.Scroll(delta)
    UI.offset = math.max(0, math.min((UI.count or 0) - ROWS, (UI.offset or 0) + delta))
    UI.Refresh()
end

local function ShowDetail(entries)
    local key = UI.selected
    if not key and entries[1] then key = entries[1].key end
    UI.model:Hide()
    UI.bigIcon:Hide()
    UI.dName:SetText("")
    UI.dInfo:SetText("")
    if not key then
        UI.dName:SetText("|cff999999아직 등록된 것이 없습니다|r")
        UI.dInfo:SetText(UI.book == "monster" and ("몬스터를 " .. data.kills .. "번 잡으면 등록됩니다") or "초록 이상 장비를 얻으면 등록됩니다")
        return
    end
    if UI.book == "monster" then
        local m = data.monsters[key]
        if not m then return end
        if m.display > 0 then
            UI.model:Show()
            UI.model:ClearModel()
            UI.model:SetDisplayInfo(m.display)
            UI.model:SetFacing(UI.model.facing or 0)
        end
        UI.dName:SetText((m.registered and "|cffffd100" or "|cffcccccc") .. m.name .. "|r")
        local lines = {}
        if CLASS_NAME[m.class] then lines[#lines + 1] = CLASS_COLOR[m.class] .. CLASS_NAME[m.class] .. "|r" end
        if m.registered then
            lines[#lines + 1] = "|cff00ff00등록 완료|r"
        else
            lines[#lines + 1] = string.format("처치 %d / %d", m.progress, data.kills)
            lines[#lines + 1] = string.format("|cffff8040%d번 더 잡으면 등록|r", math.max(0, data.kills - m.progress))
        end
        UI.dInfo:SetText(table.concat(lines, "\n"))
    else
        local name, quality, level, equipLoc = ItemInfo(key)
        UI.bigIcon:Show()
        UI.bigIcon:SetTexture(ItemIcon(key))
        UI.dName:SetText(QualityColor(quality) .. (name or ("아이템 " .. key)) .. "|r")
        local lines = { "|cff00ff00등록 완료|r" }
        if level then lines[#lines + 1] = "아이템 레벨 " .. level end
        if equipLoc and equipLoc ~= "" and _G[equipLoc] then lines[#lines + 1] = _G[equipLoc] end
        lines[#lines + 1] = "|cff999999마우스를 올리면 자세히 보입니다|r"
        UI.dInfo:SetText(table.concat(lines, "\n"))
    end
end

function UI.Refresh()
    if not UI.frame or not UI.frame:IsShown() then return end
    UI.tabMon:SetActive(UI.book == "monster")
    UI.tabItem:SetActive(UI.book == "item")
    for _, b in ipairs(UI.filters) do
        b:SetActive(b.key == UI.filter)
        b:SetShown(UI.book == "monster" or b.key ~= "wip")
    end

    local isMon = UI.book == "monster"
    local count = isMon and data.monCount or data.itemCount
    local step = math.max(1, isMon and data.monStep or data.itemStep)
    local per = isMon and data.monPer or data.itemPer
    local inStep = count % step
    local nextAt = count - inStep + step
    UI.progText:SetText(string.format("%s  |cffffd100%d종|r 등록   ·   다음 보상 %d종 (|cff00ff00모든 능력치 +%d|r)까지 %d종 남음",
        isMon and "몬스터" or "아이템", count, nextAt, per, nextAt - count))
    UI.bar:SetMinMaxValues(0, step)
    UI.bar:SetValue(inStep)
    UI.barText:SetText(inStep .. " / " .. step)
    UI.bonus:SetText("도감 보너스: 모든 능력치 +" .. (data.bonus or 0))

    local entries = Filtered()
    UI.count = #entries
    UI.offset = math.max(0, math.min(UI.offset or 0, #entries - ROWS))
    for i, row in ipairs(UI.rows) do
        local e = entries[i + UI.offset]
        row.key = e and e.key
        if e then
            row:Show()
            if isMon then
                row.icon:SetTexture(e.m.registered and "Interface\\Icons\\INV_Misc_Bone_HumanSkull_01" or "Interface\\Icons\\INV_Misc_QuestionMark")
                row.icon:SetDesaturated(not e.m.registered)
                row.name:SetText((e.m.registered and "|cffffffff" or "|cff9d9d9d") .. e.name .. "|r")
                row.state:SetText(e.m.registered and "|cff00ff00등록|r" or string.format("|cffff8040%d / %d|r", e.m.progress, data.kills))
            else
                row.icon:SetTexture(ItemIcon(e.key))
                row.icon:SetDesaturated(false)
                row.name:SetText(QualityColor(e.quality) .. e.name .. "|r")
                row.state:SetText("|cff00ff00등록|r")
            end
            row.sel:SetShown(UI.selected == e.key)
        else
            row:Hide()
        end
    end
    if #entries == 0 then
        UI.page:SetText("목록이 비어 있습니다")
    else
        UI.page:SetText(string.format("%d - %d / %d", UI.offset + 1, math.min(UI.offset + ROWS, #entries), #entries))
    end
    ShowDetail(entries)
end

-- ---------------------------------------------------------------- server link
local function AskServer()
    local send = C_ChatInfo and C_ChatInfo.SendAddonMessage or SendAddonMessage
    if not send then return end
    local channel, target = "WHISPER", UnitName("player")
    if IsInRaid and IsInRaid() then channel, target = "RAID", nil
    elseif IsInGroup and IsInGroup() then channel, target = "PARTY", nil end
    pcall(send, PREFIX, "SYNC", channel, target)
end

local receiving
local function OnServer(body)
    local kind = string.sub(body, 1, 1)
    local rest = string.sub(body, 3)
    if kind == "B" then
        local f = SplitPlain(rest, "|")
        receiving = NewData()
        receiving.kills, receiving.monStep, receiving.monPer = tonumber(f[1]) or 3, tonumber(f[2]) or 10, tonumber(f[3]) or 1
        receiving.itemStep, receiving.itemPer = tonumber(f[4]) or 10, tonumber(f[5]) or 1
        receiving.bonus, receiving.monCount, receiving.itemCount = tonumber(f[6]) or 0, tonumber(f[7]) or 0, tonumber(f[8]) or 0
    elseif kind == "M" and receiving then
        local keep = data
        data = receiving
        for _, record in ipairs(SplitPlain(rest, ";")) do ReadMonster(record) end
        data = keep
    elseif kind == "I" and receiving then
        for _, entry in ipairs(SplitPlain(rest, ";")) do
            local id = tonumber(entry)
            if id then receiving.items[id] = true end
        end
    elseif kind == "E" and receiving then
        data = receiving
        receiving = nil
        UI.synced = true
        db.chars[UnitName("player") or "?"] = data
        UI.Refresh()
    elseif kind == "m" then
        ReadMonster(rest)
        UI.Refresh()
    elseif kind == "i" then
        local id = tonumber(rest)
        if id then data.items[id] = true end
        UI.Refresh()
    elseif kind == "S" then
        local f = SplitPlain(rest, "|")
        data.bonus, data.monCount, data.itemCount = tonumber(f[1]) or data.bonus, tonumber(f[2]) or data.monCount, tonumber(f[3]) or data.itemCount
        UI.Refresh()
    end
end

-- ---------------------------------------------------------------- open / close
function ForeverCodex_Toggle()
    if not UI.frame then return end
    if UI.frame:IsShown() then
        UI.frame:Hide()
    else
        UI.frame:Show()
        UI.Refresh()
        if not next(data.monsters) and not next(data.items) then AskServer() end
    end
end

SLASH_FOREVERCODEX1 = "/도감"
SLASH_FOREVERCODEX2 = "/codex"
SlashCmdList.FOREVERCODEX = function(msg)
    msg = msg and strtrim(msg) or ""
    local size = string.match(msg, "^크기%s*([%d%.]+)") or string.match(msg, "^scale%s*([%d%.]+)")
    if size then
        local scale = math.max(0.6, math.min(2.0, tonumber(size) or 1))
        db.scale = scale
        UI.frame:SetScale(scale)
        Print("창 크기 " .. scale)
    elseif msg == "새로고침" or msg == "sync" then
        AskServer()
        Print("서버에 도감을 다시 받아옵니다")
    else
        ForeverCodex_Toggle()
    end
end

local events = CreateFrame("Frame")
events:RegisterEvent("ADDON_LOADED")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("GET_ITEM_INFO_RECEIVED")
events:SetScript("OnEvent", function(_, event, arg1, arg2)
    if event == "ADDON_LOADED" and arg1 == ADDON then
        ForeverCodexDB = ForeverCodexDB or {}
        db = ForeverCodexDB
        db.chars = db.chars or {}
        db.scale = db.scale or 1.15
        local reg = C_ChatInfo and C_ChatInfo.RegisterAddonMessagePrefix or RegisterAddonMessagePrefix
        if reg then pcall(reg, PREFIX) end
        data = NewData()
        Build()
        UI.frame:SetScale(db.scale)
        if db.point then
            UI.frame:ClearAllPoints()
            UI.frame:SetPoint(db.point[1], UIParent, db.point[2], db.point[3], db.point[4])
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        if not db then return end
        local saved = db.chars[UnitName("player") or "?"]
        if saved and not next(data.monsters) and not next(data.items) then data = saved end
        -- the server sends the books by itself after login; after a /reload ask for them
        if C_Timer and C_Timer.After then C_Timer.After(8, function()
            if not receiving and not UI.synced then AskServer() end
        end) end
    elseif event == "CHAT_MSG_ADDON" then
        if IsSecretValue(arg1) or IsSecretValue(arg2) then return end
        if arg1 == PREFIX and type(arg2) == "string" and arg2 ~= "SYNC" then
            OnServer(arg2)
        end
    elseif event == "GET_ITEM_INFO_RECEIVED" then
        if UI.frame and UI.frame:IsShown() and UI.book == "item" then
            if not UI.pending then
                UI.pending = true
                C_Timer.After(0.3, function() UI.pending = false; UI.Refresh() end)
            end
        end
    end
end)
