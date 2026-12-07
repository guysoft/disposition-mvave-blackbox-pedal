-- SPDX-License-Identifier: GPL-3.0-only
local start = reaper.time_precise()
local function show_editor()
    if reaper.time_precise() - start < 1 then
        reaper.defer(show_editor)
        return
    end
    reaper.InsertTrackAtIndex(0, true)
    local track = reaper.GetTrack(0, 0)
    reaper.SetOnlyTrackSelected(track)
    reaper.GetSetMediaTrackInfo_String(track, "P_NAME", "Disposition UI test", true)
    for index = 0, math.huge do
        local ok, name, ident = reaper.EnumInstalledFX(index)
        if not ok then break end
        if name:match("^VST3: Disposition") then
            local fx = reaper.TrackFX_AddByName(track, name, false, -1)
            if fx < 0 then fx = reaper.TrackFX_AddByName(track, ident, false, -1) end
            if fx >= 0 then
                reaper.TrackFX_Show(track, fx, 3)
                return
            end
            io.stderr:write("Could not add ", name, " (", ident, ")\n")
        end
    end
    io.stderr:write("Disposition VST3 editor could not be opened\n")
end
reaper.defer(show_editor)
