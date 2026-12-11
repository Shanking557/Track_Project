set print elements 16

define track-values
  printf "ADC0 (s1-s4): "
  print adc0
  printf "ADC1 (s5-s8): "
  print adc1
  printf "Thresholds (s1-s8): "
  print TRACK_THRESHOLD
  printf "Track bitmap: "
  print /t track
end
document track-values
Print the eight filtered ADC readings, thresholds, and track bitmap.
The target must be paused.
end

define track-threshold
  if $argc != 2
    echo Usage: track-threshold INDEX VALUE\n
  else
    if $arg0 < 0 || $arg0 > 7 || $arg1 < 0 || $arg1 > 4095
      echo Invalid threshold: INDEX 0..7, VALUE 0..4095\n
    else
      set variable TRACK_THRESHOLD[$arg0] = $arg1
      print TRACK_THRESHOLD
    end
  end
end
document track-threshold
Temporarily change one RAM threshold: track-threshold INDEX VALUE.
INDEX 0..7 corresponds to s1..s8. Reset/power loss can discard changes.
end
