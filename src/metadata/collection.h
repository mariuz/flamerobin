/*
  Copyright (c) 2004-2022 The FlameRobin Development Team

  Permission is hereby granted, free of charge, to any person obtaining
  a copy of this software and associated documentation files (the
  "Software"), to deal in the Software without restriction, including
  without limitation the rights to use, copy, modify, merge, publish,
  distribute, sublicense, and/or sell copies of the Software, and to
  permit persons to whom the Software is furnished to do so, subject to
  the following conditions:

  The above copyright notice and this permission notice shall be included
  in all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
  MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
  CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
  SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#ifndef FR_COLLECTION_H
#define FR_COLLECTION_H

#include <algorithm>
#include <functional>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

#include "metadata/database.h"

class MetadataCollectionBase : public MetadataItem
{
private:
    DatabaseWeakPtr databaseM;
protected:
    MetadataCollectionBase(NodeType type, DatabasePtr database,
            const wxString& name)
        : MetadataItem(type, database.get(), name, -1), databaseM(database)
    {
    }

    // helper structs for find_if()
    struct FindByAddress
    {
        MetadataItem* itemM;

        FindByAddress(MetadataItem* item) : itemM(item) {}
        bool operator()(const MetadataItemPtr item)
        {
            wxASSERT(item);
            return item.get() == itemM;
        }
    };

    struct InsertionPosByName
    {
        wxString nameM;

        InsertionPosByName(const wxString& name) : nameM(name) {}
        bool operator()(const MetadataItemPtr item)
        {
            wxASSERT(item);
            return item->getName_() > nameM;
        }
    };

public:
    virtual DatabasePtr getDatabase() const
    {
        return databaseM.lock();
    }

    virtual bool isSystem() const { return false; }
};

template <class T>
class MetadataCollection : public MetadataCollectionBase
{
public:
    typedef typename std::shared_ptr<T> ItemType;
    typedef typename std::vector<ItemType> CollectionType;
    typedef typename CollectionType::iterator iterator;
    typedef typename CollectionType::const_iterator const_iterator;
private:
    CollectionType itemsM;
    std::unordered_map<std::string, ItemType> nameIndexM;

    static std::string makeIndexKey(const wxString& name)
    {
        return Identifier(name).get().utf8_string();
    }

    static std::string makeItemKey(const ItemType& item)
    {
        return item->getIdentifier().get().utf8_string();
    }

    void rebuildNameIndex()
    {
        nameIndexM.clear();
        nameIndexM.reserve(itemsM.size());
        for (const ItemType& item : itemsM)
            nameIndexM[makeItemKey(item)] = item;
    }

    iterator getPosition(const wxString& name)
    {
        Identifier id(name);
        for (iterator it = itemsM.begin(); it != itemsM.end(); ++it)
        {
            if ((*it)->getIdentifier().equals(id))
                return it;
        }
        return itemsM.end();
    }

    iterator getPositionMetadataId(const int id)
    {
        for (iterator it = itemsM.begin(); it != itemsM.end(); ++it)
        {
            if ((*it)->getMetadataId() == id)
                return it;
        }
        return itemsM.end();

    }

protected:
    MetadataCollection(NodeType type, DatabasePtr database,
            const wxString& name)
        : MetadataCollectionBase(type, database, name)
    {
    }

public:
    // inserts new item into list at correct position to preserve alphabetical
    // order of item names, and returns pointer to it
    ItemType insert(const wxString& name)
    {
        iterator pos = std::upper_bound(itemsM.begin(), itemsM.end(), name,
            [](const wxString& lhs, const ItemType& rhs) {
                return rhs->getName_() > lhs;
            });
        ItemType item(new T(getDatabase(), name));
        initializeLockCount(item, getLockCount());
        itemsM.insert(pos, item);
        nameIndexM[makeItemKey(item)] = item;
        notifyObservers();
        return item;
    }

    // removes item from list
    void remove(MetadataItem* item)
    {
        if (!item)
            return;
        iterator pos = std::find_if(itemsM.begin(), itemsM.end(),
            FindByAddress(item));
        if (pos != itemsM.end())
        {
            nameIndexM.erase(makeItemKey(*pos));
            itemsM.erase(pos);
            notifyObservers();
        }
    }

    void insertItem(ItemType item)
    {
        const wxString& itemName = item->getName_();
        iterator pos = std::upper_bound(itemsM.begin(), itemsM.end(), itemName,
            [](const wxString& lhs, const ItemType& rhs) {
                return rhs->getName_() > lhs;
            });
        itemsM.insert(pos, item);
        nameIndexM[makeItemKey(item)] = item;
        notifyObservers();
    }

    void setItems(wxArrayString names)
    {
        DatabasePtr database = getDatabase();
        CollectionType newItems;
        newItems.reserve(names.size());
        for (size_t i = 0; i < names.size(); ++i)
        {
            ItemType existing = findByName(names[i]);
            if (!existing)
            {
                ItemType item(new T(database, names[i]));
                newItems.push_back(item);
                initializeLockCount(item, getLockCount());
            }
            else
                newItems.push_back(existing);
        }
        setItems(std::move(newItems));
    }

    void setInactiveItems(wxArrayString names)
    {
        for (size_t i = 0; i < names.size(); ++i)
        {
            ItemType item = findByName(names[i]);
            if (item) {
                item.get()->setActive(false);
            }
        }
    }

    void setItems(CollectionType items)
    {
        if (itemsM != items)
        {
            itemsM = std::move(items);
            rebuildNameIndex();
            notifyObservers();
        }
        setChildrenLoaded(true);
    }

    inline iterator begin()
    {
        if (!childrenLoaded())
            return itemsM.end();
        return itemsM.begin();
    };

    inline iterator end()
    {
        return itemsM.end();
    };

    inline bool empty() const
    {
        if (!childrenLoaded())
            return true;
        return itemsM.empty();
    };

    inline void clear()
    {
        if (!itemsM.empty())
        {
            itemsM.clear();
            nameIndexM.clear();
            notifyObservers();
        }
    };

    ItemType findByName(const wxString& name)
    {
        auto it = nameIndexM.find(makeIndexKey(name));
        return (it != nameIndexM.end()) ? it->second : ItemType();
    };

    ItemType findByMetadataId(const int id)
    {
        iterator it = getPositionMetadataId(id);
        return (it != itemsM.end()) ? (*it) : ItemType();
    }

    // returns vector of all subnodes
    virtual bool getChildren(std::vector<MetadataItem *>& temp)
    {
        if (!childrenLoaded())
            return false;
        std::transform(itemsM.begin(), itemsM.end(),
            std::back_inserter(temp), std::mem_fn(&ItemType::get));
        return !itemsM.empty();
    }

    virtual size_t getChildrenCount() const
    {
        if (!childrenLoaded())
            return 0;
        return itemsM.size();
    }

protected:
    virtual void lockChildren()
    {
        for (iterator it = itemsM.begin(); it != itemsM.end(); ++it)
            (*it)->lockSubject();
    }

    virtual void unlockChildren()
    {
        for (iterator it = itemsM.begin(); it != itemsM.end(); ++it)
            (*it)->unlockSubject();
    }
};

#endif
