#include "btree.h"
#include "page_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIN_KEYS (MAX_KEYS / 2)

/*
 * Allocates a new page ID for B-Tree storage.
 */
uint32_t btree_allocate_page(BTreeMeta* meta) {
    uint32_t id = meta->next_page_id++;
    meta->num_pages++;
    return id;
}

/*
 * Reads a B-Tree node from buffer cache or disk.
 */
bool btree_read_node(BTreeMeta* meta, uint32_t page_id, BTreeNode* out_node) {
    if (!meta || page_id == 0 || !out_node) {
        return false;
    }
    
    if (meta->cache) {
        BTreeNode* cached = cache_get_page(meta->cache, page_id);
        if (cached) {
            *out_node = *cached;
            return true;
        }
    }
    
    return btree_read_node_disk(meta, page_id, out_node);
}

/*
 * Reads a B-Tree node directly from physical disk file.
 */
bool btree_read_node_disk(BTreeMeta* meta, uint32_t page_id, BTreeNode* out_node) {
    if (!meta || !meta->file || page_id == 0 || !out_node) {
        return false;
    }
    long offset = (long)page_id * sizeof(BTreeNode);
    if (fseek(meta->file, offset, SEEK_SET) != 0) {
        return false;
    }
    if (fread(out_node, sizeof(BTreeNode), 1, meta->file) != 1) {
        return false;
    }
    if (meta->cache) {
        cache_put_page(meta->cache, page_id, out_node);
    }
    return true;
}

/*
 * Writes a B-Tree node directly to disk file.
 */
bool btree_write_node_disk(BTreeMeta* meta, uint32_t page_id, BTreeNode* node) {
    if (!meta || !meta->file || page_id == 0 || !node) {
        return false;
    }
    long offset = (long)page_id * sizeof(BTreeNode);
    if (fseek(meta->file, offset, SEEK_SET) != 0) {
        return false;
    }
    if (fwrite(node, sizeof(BTreeNode), 1, meta->file) != 1) {
        return false;
    }
    fflush(meta->file);
    return true;
}

/*
 * Writes a B-Tree node to cache and marks it dirty.
 */
bool btree_write_node(BTreeMeta* meta, uint32_t page_id, BTreeNode* node) {
    if (!meta || page_id == 0 || !node) {
        return false;
    }
    node->page_id = page_id;
    node->is_dirty = true;
    if (meta->cache) {
        cache_put_page(meta->cache, page_id, node);
    } else {
        btree_write_node_disk(meta, page_id, node);
    }
    return true;
}

/*
 * Opens or creates a B-Tree storage file.
 */
bool btree_init(const char* filepath, BTreeMeta* meta) {
    if (!meta || !filepath) {
        return false;
    }
    
    meta->cache = NULL;
    meta->file = fopen(filepath, "r+b");
    if (!meta->file) {
        meta->file = fopen(filepath, "w+b");
        if (!meta->file) {
            return false;
        }
        
        meta->root_page_id = 1;
        meta->next_page_id = 2;
        meta->num_pages = 1;
        
        BTreeNode root;
        memset(&root, 0, sizeof(BTreeNode));
        root.page_id = 1;
        root.is_leaf = true;
        root.num_keys = 0;
        root.num_children = 0;
        root.is_dirty = false;
        
        if (!btree_write_node_disk(meta, 1, &root)) {
            fclose(meta->file);
            return false;
        }
        
        fseek(meta->file, 0, SEEK_SET);
        uint32_t meta_fields[3] = {meta->root_page_id, meta->next_page_id, meta->num_pages};
        fwrite(meta_fields, sizeof(uint32_t), 3, meta->file);
        fflush(meta->file);
    } else {
        fseek(meta->file, 0, SEEK_SET);
        uint32_t meta_fields[3];
        if (fread(meta_fields, sizeof(uint32_t), 3, meta->file) == 3) {
            meta->root_page_id = meta_fields[0];
            meta->next_page_id = meta_fields[1];
            meta->num_pages = meta_fields[2];
        } else {
            fclose(meta->file);
            return false;
        }
    }
    return true;
}

/*
 * Persists header fields to disk.
 */
static void btree_save_header(BTreeMeta* meta) {
    if (meta && meta->file) {
        fseek(meta->file, 0, SEEK_SET);
        uint32_t meta_fields[3] = {meta->root_page_id, meta->next_page_id, meta->num_pages};
        fwrite(meta_fields, sizeof(uint32_t), 3, meta->file);
        fflush(meta->file);
    }
}

/*
 * Closes the B-Tree file handle and flushes dirty cache pages.
 */
void btree_close(BTreeMeta* meta) {
    if (!meta || !meta->file) {
        return;
    }
    
    btree_save_header(meta);
    if (meta->cache) {
        cache_flush_all(meta->cache);
    }
    
    fclose(meta->file);
    meta->file = NULL;
}

/*
 * Splits a full child node into two nodes during insertion.
 */
static bool btree_split_child(BTreeMeta* meta, BTreeNode* parent, int child_index) {
    BTreeNode full_child, new_child;
    if (!btree_read_node(meta, parent->children[child_index], &full_child)) {
        return false;
    }
    
    memset(&new_child, 0, sizeof(BTreeNode));
    new_child.page_id = btree_allocate_page(meta);
    new_child.is_leaf = full_child.is_leaf;
    new_child.num_keys = MIN_KEYS;
    new_child.is_dirty = true;
    
    for (int i = 0; i < MIN_KEYS; i++) {
        new_child.entries[i] = full_child.entries[i + MIN_KEYS + 1];
    }
    
    if (!full_child.is_leaf) {
        new_child.num_children = MIN_KEYS + 1;
        for (int i = 0; i < MIN_KEYS + 1; i++) {
            new_child.children[i] = full_child.children[i + MIN_KEYS + 1];
        }
        full_child.num_children = MIN_KEYS + 1;
    }
    
    full_child.num_keys = MIN_KEYS;
    full_child.is_dirty = true;
    
    for (int i = parent->num_children; i > child_index + 1; i--) {
        parent->children[i] = parent->children[i - 1];
    }
    parent->children[child_index + 1] = new_child.page_id;
    parent->num_children++;
    
    for (int i = parent->num_keys; i > child_index; i--) {
        parent->entries[i] = parent->entries[i - 1];
    }
    parent->entries[child_index] = full_child.entries[MIN_KEYS];
    parent->num_keys++;
    parent->is_dirty = true;
    
    return btree_write_node(meta, full_child.page_id, &full_child) &&
           btree_write_node(meta, new_child.page_id, &new_child) &&
           btree_write_node(meta, parent->page_id, parent);
}

/*
 * Inserts a key into a non-full node recursively.
 */
static bool btree_insert_non_full(BTreeMeta* meta, uint32_t page_id, long long key, uint32_t page_num, uint16_t slot_num) {
    BTreeNode node;
    if (!btree_read_node(meta, page_id, &node)) {
        return false;
    }
    
    int i = node.num_keys - 1;
    if (node.is_leaf) {
        while (i >= 0 && key < node.entries[i].key) {
            node.entries[i + 1] = node.entries[i];
            i--;
        }
        node.entries[i + 1].key = key;
        node.entries[i + 1].page_num = page_num;
        node.entries[i + 1].slot_num = slot_num;
        node.num_keys++;
        node.is_dirty = true;
        return btree_write_node(meta, page_id, &node);
    } else {
        while (i >= 0 && key < node.entries[i].key) {
            i--;
        }
        i++;
        
        BTreeNode child;
        if (!btree_read_node(meta, node.children[i], &child)) {
            return false;
        }
        if (child.num_keys == MAX_KEYS) {
            if (!btree_split_child(meta, &node, i)) {
                return false;
            }
            if (!btree_read_node(meta, page_id, &node)) {
                return false;
            }
            if (key > node.entries[i].key) {
                i++;
            }
        }
        return btree_insert_non_full(meta, node.children[i], key, page_num, slot_num);
    }
}

/*
 * Inserts a primary key and physical location into the B-Tree index.
 */
bool btree_insert(BTreeMeta* meta, long long key, uint32_t page_num, uint16_t slot_num) {
    if (!meta) {
        return false;
    }
    
    BTreeNode root;
    if (!btree_read_node(meta, meta->root_page_id, &root)) {
        return false;
    }
    
    if (root.num_keys == MAX_KEYS) {
        BTreeNode new_root;
        memset(&new_root, 0, sizeof(BTreeNode));
        new_root.page_id = btree_allocate_page(meta);
        new_root.is_leaf = false;
        new_root.num_keys = 0;
        new_root.num_children = 1;
        new_root.children[0] = meta->root_page_id;
        new_root.is_dirty = true;
        
        if (!btree_split_child(meta, &new_root, 0)) {
            return false;
        }
        meta->root_page_id = new_root.page_id;
        btree_save_header(meta);
        if (!btree_write_node(meta, new_root.page_id, &new_root)) {
            return false;
        }
        return btree_insert_non_full(meta, meta->root_page_id, key, page_num, slot_num);
    } else {
        return btree_insert_non_full(meta, meta->root_page_id, key, page_num, slot_num);
    }
}

/*
 * Searches a subtree recursively for a key.
 */
static bool btree_search_node(BTreeMeta* meta, uint32_t page_id, long long key, uint32_t* page_num, uint16_t* slot_num) {
    if (page_id == 0) {
        return false;
    }
    BTreeNode node;
    if (!btree_read_node(meta, page_id, &node)) {
        return false;
    }
    
    int i = 0;
    while (i < node.num_keys && key > node.entries[i].key) {
        i++;
    }
    if (i < node.num_keys && key == node.entries[i].key) {
        *page_num = node.entries[i].page_num;
        *slot_num = node.entries[i].slot_num;
        return true;
    }
    if (node.is_leaf) {
        return false;
    }
    return btree_search_node(meta, node.children[i], key, page_num, slot_num);
}

/*
 * Finds physical (page_num, slot_num) location for a primary key.
 */
bool btree_find(BTreeMeta* meta, long long key, uint32_t* page_num, uint16_t* slot_num) {
    if (!meta || !page_num || !slot_num) {
        return false;
    }
    return btree_search_node(meta, meta->root_page_id, key, page_num, slot_num);
}

/*
 * Helper to find the predecessor key in the left subtree.
 */
static void btree_get_predecessor(BTreeMeta* meta, BTreeNode* node, int idx, long long* key, uint32_t* page_num, uint16_t* slot_num) {
    BTreeNode current = *node;
    if (!current.is_leaf) {
        btree_read_node(meta, current.children[idx], &current);
        while (!current.is_leaf) {
            btree_read_node(meta, current.children[current.num_children - 1], &current);
        }
    }
    *key = current.entries[current.num_keys - 1].key;
    *page_num = current.entries[current.num_keys - 1].page_num;
    *slot_num = current.entries[current.num_keys - 1].slot_num;
}

/*
 * Merges child[idx] and child[idx + 1] inside parent node.
 */
static bool btree_merge_children(BTreeMeta* meta, BTreeNode* parent, int idx) {
    BTreeNode left, right;
    if (!btree_read_node(meta, parent->children[idx], &left) ||
        !btree_read_node(meta, parent->children[idx + 1], &right)) {
        return false;
    }
    
    // Bring parent separator down to end of left child
    left.entries[left.num_keys] = parent->entries[idx];
    left.num_keys++;
    
    // Copy all keys from right into left
    for (int i = 0; i < right.num_keys; i++) {
        left.entries[left.num_keys + i] = right.entries[i];
    }
    if (!left.is_leaf) {
        for (int i = 0; i < right.num_children; i++) {
            left.children[left.num_children + i] = right.children[i];
        }
        left.num_children += right.num_children;
    }
    left.num_keys += right.num_keys;
    
    // Shift parent entries and children left
    for (int i = idx; i < parent->num_keys - 1; i++) {
        parent->entries[i] = parent->entries[i + 1];
    }
    for (int i = idx + 1; i < parent->num_children - 1; i++) {
        parent->children[i] = parent->children[i + 1];
    }
    parent->num_keys--;
    parent->num_children--;
    parent->is_dirty = true;
    left.is_dirty = true;
    
    return btree_write_node(meta, left.page_id, &left) &&
           btree_write_node(meta, parent->page_id, parent);
}

/*
 * Borrows a key from left sibling child[idx - 1] into child[idx].
 */
static bool btree_borrow_from_left(BTreeMeta* meta, BTreeNode* parent, int idx) {
    BTreeNode child, left;
    if (!btree_read_node(meta, parent->children[idx], &child) ||
        !btree_read_node(meta, parent->children[idx - 1], &left)) {
        return false;
    }
    
    // Shift child keys right by 1
    for (int i = child.num_keys; i > 0; i--) {
        child.entries[i] = child.entries[i - 1];
    }
    if (!child.is_leaf) {
        for (int i = child.num_children; i > 0; i--) {
            child.children[i] = child.children[i - 1];
        }
        child.children[0] = left.children[left.num_children - 1];
        child.num_children++;
        left.num_children--;
    }
    
    child.entries[0] = parent->entries[idx - 1];
    child.num_keys++;
    
    parent->entries[idx - 1] = left.entries[left.num_keys - 1];
    left.num_keys--;
    
    parent->is_dirty = true;
    child.is_dirty = true;
    left.is_dirty = true;
    
    return btree_write_node(meta, child.page_id, &child) &&
           btree_write_node(meta, left.page_id, &left) &&
           btree_write_node(meta, parent->page_id, parent);
}

/*
 * Borrows a key from right sibling child[idx + 1] into child[idx].
 */
static bool btree_borrow_from_right(BTreeMeta* meta, BTreeNode* parent, int idx) {
    BTreeNode child, right;
    if (!btree_read_node(meta, parent->children[idx], &child) ||
        !btree_read_node(meta, parent->children[idx + 1], &right)) {
        return false;
    }
    
    child.entries[child.num_keys] = parent->entries[idx];
    child.num_keys++;
    
    if (!child.is_leaf) {
        child.children[child.num_children] = right.children[0];
        child.num_children++;
        for (int i = 0; i < right.num_children - 1; i++) {
            right.children[i] = right.children[i + 1];
        }
        right.num_children--;
    }
    
    parent->entries[idx] = right.entries[0];
    
    for (int i = 0; i < right.num_keys - 1; i++) {
        right.entries[i] = right.entries[i + 1];
    }
    right.num_keys--;
    
    parent->is_dirty = true;
    child.is_dirty = true;
    right.is_dirty = true;
    
    return btree_write_node(meta, child.page_id, &child) &&
           btree_write_node(meta, right.page_id, &right) &&
           btree_write_node(meta, parent->page_id, parent);
}

/*
 * Deletes a key recursively from a node, rebalancing underflows.
 */
static bool btree_delete_from_node(BTreeMeta* meta, uint32_t page_id, long long key) {
    BTreeNode node;
    if (!btree_read_node(meta, page_id, &node)) {
        return false;
    }
    
    int i = 0;
    while (i < node.num_keys && key > node.entries[i].key) {
        i++;
    }
    
    if (i < node.num_keys && key == node.entries[i].key) {
        if (node.is_leaf) {
            for (int j = i; j < node.num_keys - 1; j++) {
                node.entries[j] = node.entries[j + 1];
            }
            node.num_keys--;
            node.is_dirty = true;
            return btree_write_node(meta, page_id, &node);
        } else {
            long long pred_key;
            uint32_t pred_page;
            uint16_t pred_slot;
            btree_get_predecessor(meta, &node, i, &pred_key, &pred_page, &pred_slot);
            node.entries[i].key = pred_key;
            node.entries[i].page_num = pred_page;
            node.entries[i].slot_num = pred_slot;
            node.is_dirty = true;
            if (!btree_write_node(meta, page_id, &node)) {
                return false;
            }
            return btree_delete_from_node(meta, node.children[i], pred_key);
        }
    } else {
        if (node.is_leaf) {
            return false;
        }
        
        BTreeNode child;
        if (!btree_read_node(meta, node.children[i], &child)) {
            return false;
        }
        
        if (child.num_keys < MIN_KEYS) {
            BTreeNode left, right;
            bool left_valid = (i > 0) && btree_read_node(meta, node.children[i - 1], &left);
            bool right_valid = (i < node.num_keys) && btree_read_node(meta, node.children[i + 1], &right);
            
            if (left_valid && left.num_keys >= MIN_KEYS) {
                if (!btree_borrow_from_left(meta, &node, i)) return false;
            } else if (right_valid && right.num_keys >= MIN_KEYS) {
                if (!btree_borrow_from_right(meta, &node, i)) return false;
            } else {
                if (i < node.num_keys) {
                    if (!btree_merge_children(meta, &node, i)) return false;
                } else {
                    if (!btree_merge_children(meta, &node, i - 1)) return false;
                    i--;
                }
            }
            // Re-read updated node after rebalancing
            if (!btree_read_node(meta, page_id, &node)) return false;
        }
        return btree_delete_from_node(meta, node.children[i], key);
    }
}

/*
 * Removes a primary key from the B-Tree index.
 */
bool btree_delete(BTreeMeta* meta, long long key) {
    if (!meta) {
        return false;
    }
    bool result = btree_delete_from_node(meta, meta->root_page_id, key);
    if (result) {
        BTreeNode root;
        if (btree_read_node(meta, meta->root_page_id, &root)) {
            if (root.num_keys == 0 && !root.is_leaf) {
                meta->root_page_id = root.children[0];
                btree_save_header(meta);
            }
        }
    }
    return result;
}
