# LRC 解析依赖: iconv(字符集转换) + uchardet(编码检测)
find_package(Iconv REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(UCHARDET REQUIRED uchardet IMPORTED_TARGET)
