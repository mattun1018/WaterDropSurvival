#!/bin/sh
# 4コマ（集まる→山に乗る→割れる→散る）を2×2に並べた1枚画像を作る。
# 使い方: sh split_phases.sh <出力jpg>
set -eu
OUT=${1:-picture/pp_split.jpg}
DIR=$(cd "$(dirname "$0")" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 "$DIR/split_phases.py" "$TMP"

FONT="/System/Library/Fonts/ヒラギノ角ゴシック W5.ttc"
CAP_H=80
TXT="fontfile='$FONT':fontcolor=0xE6ECF5:fontsize=30:x=(w-text_w)/2:y=h-$CAP_H+18"
LBL="fontfile='$FONT':fontsize=22:x=(w-text_w)/2"
# 低い側が下（①）と上（②〜④）の2通り。リングの外側に高低を書く
DOWN="drawtext=$LBL:fontcolor=0x8A93A6:y=18:text='高い',drawtext=$LBL:fontcolor=0xD8E0EE:y=440:text='低い'"
UP="drawtext=$LBL:fontcolor=0xD8E0EE:y=18:text='低い',drawtext=$LBL:fontcolor=0x8A93A6:y=440:text='高い'"

ffmpeg -y -loglevel error \
  -i "$TMP/phase1.ppm" -i "$TMP/phase2.ppm" -i "$TMP/phase3.ppm" -i "$TMP/phase4.ppm" \
  -filter_complex "
    [0]$DOWN,pad=480:480+$CAP_H:0:0:black,drawtext=$TXT:text='① 最下点に集まる'[a];
    [1]$UP,pad=480:480+$CAP_H:0:0:black,drawtext=$TXT:text='② 真逆へ倒すと山の頂上に'[b];
    [2]$UP,pad=480:480+$CAP_H:0:0:black,drawtext=$TXT:text='③ 左右へ転がり落ちる'[c];
    [3]$UP,pad=480:480+$CAP_H:0:0:black,drawtext=$TXT:text='④ リングじゅうに散らばる'[d];
    [a]pad=iw+40:ih:0:0:black[a2];
    [c]pad=iw+40:ih:0:0:black[c2];
    [a2][b]hstack[r1];
    [r1]pad=iw:ih+30:0:0:black[r1p];
    [c2][d]hstack[r2];
    [r1p][r2]vstack,pad=iw+60:ih+110:30:20:black,
      drawtext=fontfile='$FONT':fontcolor=0x9AA3B4:fontsize=26:x=(w-text_w)/2:y=h-62:text='灰色の矢印 ＝ 坂を下る向き（傾けたほう）',
      format=yuvj444p" \
  -frames:v 1 -q:v 2 "$OUT"
