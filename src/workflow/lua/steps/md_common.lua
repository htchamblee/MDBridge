-- What the MD step types with a separately run script share (MDATK 0.1.4.1 mdatk/workflows/base.py: the
-- waiting exit of MDATK 0.0.10 / 0.0.13, MDATK's own code, ported; milestone 9 B1, DIFFERENCES WG-44). Read it
-- with
--
--   local md = mdb.require("md_common")
--
-- Interface:
--   md.WAITING_STATUS                       75: the exit status of a main script that waits for its separately
--                                           run script (sysexits' EX_TEMPFAIL); the runner reports the step as
--                                           waiting, not as failed
--   md.waiting_file(script)                 <script>.waiting: the file a main script in the 'exit 0' waiting
--                                           mode (the step's waiting_exit "file") leaves beside itself
--   md.separate_check(script, finished, what, flag)
--                                           (head, tail): the lines that define separate_done (the shell tests
--                                           `finished`, all true once the separate `script` has finished; with
--                                           `flag`, the waiting file is removed first) and those that stop the
--                                           script while it has not finished (exit 75, or the flag written and
--                                           exit 0)
--   md.waiting_done(flag)                   the last lines of a main script in the 'exit 0' mode (none without
--                                           a flag)
--   md.skip_when_done(lines, what)          `lines` (the work the separate script starts from) run only while
--                                           separate_done fails

local M = {api = 1, version = "1.0", module = "md_common"}

M.WAITING_STATUS = 75
M.WAITING_EXT = ".waiting"

function M.waiting_file(script)
    return script .. M.WAITING_EXT
end

local function extend(list, more)
    for _, x in ipairs(more) do
        list[#list + 1] = x
    end
    return list
end

function M.separate_check(script, finished, what, flag)
    flag = flag or ""
    local head = {"# " .. what:sub(1, 1):upper() .. what:sub(2) .. " run in a separate script, e.g. on a cluster: this "
                  .. "step is complete once", "# bash " .. script .. " has finished", "separate_done() {"}
    for k, t in ipairs(finished) do
        head[#head + 1] = "  " .. t .. (k < #finished and " &&" or "")
    end
    extend(head, {"}", ""})
    if flag ~= "" then
        extend(head, {"# While they have not finished, this script exits 0 and leaves " .. flag,
                      "# (instead of exit status " .. M.WAITING_STATUS .. "); every run starts without it",
                      "rm -f " .. flag, ""})
    end
    local tail = {"# The step is not complete before " .. what .. " have finished",
                  "if ! separate_done; then",
                  '  echo "WAITING: ' .. what .. ' have not finished. Run them (e.g. on a cluster) with:" >&2',
                  '  echo "  bash $PWD/' .. script .. '" >&2',
                  '  echo "then run this script again." >&2'}
    if flag ~= "" then
        extend(tail, {'  echo "WAITING: ' .. what .. ' have not finished: bash ' .. script
                      .. ', then this script again" > ' .. flag, "  exit 0"})
    else
        tail[#tail + 1] = "  exit " .. M.WAITING_STATUS
    end
    extend(tail, {"fi", ""})
    return head, tail
end

function M.waiting_done(flag)
    if flag == nil or flag == "" then
        return {}
    end
    return {"# The step is complete: it no longer waits", "rm -f " .. flag, ""}
end

function M.skip_when_done(lines, what)
    if #lines == 0 then
        return {}
    end
    local body = {}
    for _, line in ipairs(lines) do
        body[#body + 1] = line
    end
    while #body > 0 and mdb.text.strip(body[#body]) == "" do
        body[#body] = nil
    end
    local heredoc = false
    for _, line in ipairs(body) do
        if line:find("<<", 1, true) then
            heredoc = true
        end
    end
    if not heredoc then  -- here-documents must keep their lines as they are
        for k, line in ipairs(body) do
            if line ~= "" then
                body[k] = "  " .. line
            end
        end
    end
    local out = {"if separate_done; then", '  echo "' .. what .. ' have finished: the work before them is not run again"',
                 "else"}
    extend(out, body)
    extend(out, {"fi", ""})
    return out
end

return M
