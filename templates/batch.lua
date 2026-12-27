return function(peak, total, count)
  local mean = total / count
  return string.format("N %d    Mean %.1f    Peak %d    Peak - mean %.1f", count, mean, peak, peak - mean)
end
