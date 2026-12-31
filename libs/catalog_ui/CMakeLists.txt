# The console's pages about software: the catalogue, its packages, the categories of machines, and what is assigned to them (QML module
# Updraft.Fleet.Catalog, types only). CatalogStore is the only way to the catalogue.
updraft_add_library(catalog_ui MOC
  SOURCES
          include/updraft/catalog_ui/AssignDesk.h src/AssignDesk.cpp
          include/updraft/catalog_ui/AssignForm.h src/AssignForm.cpp
          include/updraft/catalog_ui/CatalogDesk.h src/CatalogDesk.cpp
          include/updraft/catalog_ui/CatalogStore.h src/CatalogStore.cpp
          include/updraft/catalog_ui/ReleaseLibrary.h src/ReleaseLibrary.cpp
          include/updraft/catalog_ui/PackageForm.h src/PackageForm.cpp
          include/updraft/catalog_ui/ProductList.h src/ProductList.cpp
          include/updraft/catalog_ui/SoftwareDesk.h src/SoftwareDesk.cpp
          include/updraft/catalog_ui/SortingDesk.h src/SortingDesk.cpp
          include/updraft/catalog_ui/SortingForm.h src/SortingForm.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::console_core Updraft::fleet_forms Updraft::packager Updraft::pictures Updraft::software_ui Updraft::keys Updraft::publish Updraft::qt_convert Updraft::quick_style Qt6::Widgets Qt6::Quick)
updraft_add_qml(catalog_ui URI Updraft.Fleet.Catalog NEEDS console_core fleet_forms software_ui quick_style USES Updraft.Style Updraft.Fleet.Core Updraft.Fleet.Forms Updraft.Software)
