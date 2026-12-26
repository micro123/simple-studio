local rules = {}

function rules.validated(draft)
  local category, amount = draft:gsub("，", ","):match("^%s*([^,]-)%s*,%s*(.-)%s*$")
  if not category or category == "" or category:find("[\n\r\t]") or utf8.len(category) > 48 then
    return nil, "请输入有效分类"
  end
  if not amount:match("^%-?%d+$") or #amount > 9 then
    return nil, "金额需要整数，最多 9 个字符"
  end
  return category, tonumber(amount)
end

function rules.totals(records)
  local income, expense = 0, 0
  for _, row in ipairs(records) do
    if row[2] > 0 then income = income + row[2] else expense = expense - row[2] end
  end
  return income, expense
end

function rules.restore(state)
  assert(type(state.draft) == "string" and (state.window == "" or state.window == "edit"), "草稿不兼容")
  local found = state.key == ""
  for _, row in ipairs(state.records) do
    if row.id == state.key then found = true end
  end
  assert(found, "正在编辑的记录已不存在")
  return rules.totals(state.records)
end

return rules
