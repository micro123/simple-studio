-- Evaluate the last C++ batch again when the alarm threshold changes.
local limit = 110
return function(peak, total, count)
  assert(limit > 0 and count > 0, "Invalid signal limit or sample count")
  return string.format(
    "Limit %d    Peak %d    Mean %.1f    %s",
    limit,
    peak,
    total / count,
    peak > limit and "High" or "Normal"
  )
end
