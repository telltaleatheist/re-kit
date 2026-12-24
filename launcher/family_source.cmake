# A family's family.json, its sources and its catalog as a source file, for a launcher (rekit_add_launcher) and the tests.
function(rekit_family_source out family_file catalog_file)
  file(READ ${family_file} family)
  string(JSON sources GET "${family}" sources)
  file(READ ${catalog_file} catalog)
  # One raw literal each: MSVC takes up to 16380 bytes in one.
  foreach(v family sources catalog)
    string(LENGTH "${${v}}" n)
    if(n GREATER 16000 OR "${${v}}" MATCHES "\\)rekit\"")
      message(FATAL_ERROR "rekit_add_launcher: the ${v} text is ${n} bytes, or holds the literal's end: split the literal")
    endif()
  endforeach()
  file(CONFIGURE OUTPUT ${out}
       CONTENT "// Written by rekit_add_launcher from ${family_file}: do not edit.\nnamespace sdlfe::family {\nextern const char kFamilyJson[];\nconst char kFamilyJson[] = R\"rekit(@family@)rekit\";\n}  // namespace sdlfe::family\nnamespace upgrades::update {\nextern const char kBuiltinSources[];\nconst char kBuiltinSources[] = R\"rekit(@sources@)rekit\";\nextern const char kBuiltinCatalog[];\nconst char kBuiltinCatalog[] = R\"rekit(@catalog@)rekit\";\n}  // namespace upgrades::update\n"
       @ONLY)
endfunction()
