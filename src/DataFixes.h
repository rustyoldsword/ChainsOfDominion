#pragma once

// Bugs in DiaryOfMine.esm 8.5.6f records, fixed in memory when the data is loaded (the ESM stays the untouched
// master; nothing is written to a plugin). Each fix checks the record still looks as expected and logs what it did.
namespace CoD::DataFixes
{
	void Define();   // plugin load: the settings behind the switchable records
	void Install();  // kDataLoaded
}
