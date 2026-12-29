# assets/General（所有角色共用的配图池）

- 气泡配图（互动 → 图片目录）与趣图弹窗（彩蛋 → 弹窗图片目录）的默认目录：`assets/General`。
- 这里的图片**所有角色**都可以使用：解析时角色专属池（`big_blue_fat_fish` / `xiaoke` / `other`）
  与 `General` 合并取图；角色专属池没有图片时只用 `General`。
- 支持常见图片格式：png / jpg / jpeg / webp / gif / bmp（弹窗另支持 tif / tiff）。
- 把想给所有角色共用的图片放进这个文件夹即可；角色专属图片放各自的文件夹：
  - `assets/big_blue_fat_fish/`：dafeiyu 系角色（dafeiyu、dafeiyu-2.0.0 …）
  - `assets/xiaoke/`：xiaoke 系角色（xiaoke、xiaoke-…）
  - `assets/other/`：未指定角色（上面几类之外的其它角色）
