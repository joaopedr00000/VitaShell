/*
  VitaShell
  Copyright (C) 2015-2018, TheFloW

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "main.h"
#include "browser.h"
#include "archive.h"
#include "psarc.h"
#include "file.h"
#include "utils.h"
#include "elf.h"

static int is_psarc = 0;
static char archive_file[MAX_PATH_LENGTH];
static int archive_path_start = 0;
struct archive *archive_fd = NULL;
static int need_password = 0;
static char password[128];

int checkForUnsafeImports(const Elf32_Ehdr *ehdr, const Elf32_Phdr *phdr, void *buffer);
char *uncompressBuffer(const Elf32_Ehdr *ehdr, const Elf32_Phdr *phdr, const segment_info *segment,
                       const char *buffer);

void waitpid() {}
void __archive_create_child() {}
void __archive_check_child() {}

struct archive_data {
  char *filename;
  SceUID fd;
  void *buffer;
  int block_size;
};

static const char *file_passphrase(struct archive *a, void *client_data) {
  return password;
}

static int file_open(struct archive *a, void *client_data) {
  struct archive_data *archive_data = client_data;
  
  archive_data->fd = sceIoOpen(archive_data->filename, SCE_O_RDONLY, 0);
  if (archive_data->fd < 0)
    return ARCHIVE_FATAL;
  
  archive_data->buffer = memalign(4096, TRANSFER_SIZE);
  if (!archive_data->buffer) { sceIoClose(archive_data->fd); archive_data->fd = -1; return ARCHIVE_FATAL; }
  archive_data->block_size = TRANSFER_SIZE;
  
  return ARCHIVE_OK;
}

static ssize_t file_read(struct archive *a, void *client_data, const void **buff) {
  struct archive_data *archive_data = client_data;
  *buff = archive_data->buffer;
  return sceIoRead(archive_data->fd, archive_data->buffer, archive_data->block_size);
}

static int64_t file_skip(struct archive *a, void *client_data, int64_t request) {
  struct archive_data *archive_data = client_data;
  int64_t old_offset, new_offset;

  if ((old_offset = sceIoLseek(archive_data->fd, 0, SCE_SEEK_CUR)) >= 0 &&
      (new_offset = sceIoLseek(archive_data->fd, request, SCE_SEEK_CUR)) >= 0)
    return new_offset - old_offset;

  return -1;
}

static int64_t file_seek(struct archive *a, void *client_data, int64_t request, int whence) {
  struct archive_data *archive_data = client_data;
  int64_t r;

  r = sceIoLseek(archive_data->fd, request, whence);
  if (r >= 0)
    return r;

  return ARCHIVE_FATAL;
}

static int file_close2(struct archive *a, void *client_data) {
  struct archive_data *archive_data = client_data;

  if (archive_data->fd >= 0) {
    sceIoClose(archive_data->fd);
    archive_data->fd = -1;
  }

  free(archive_data->buffer);
  archive_data->buffer = NULL;

  return ARCHIVE_OK;
}

static int file_close(struct archive *a, void *client_data) {
  struct archive_data *archive_data = client_data;
  file_close2(a, client_data);
  free(archive_data->filename);
  free(archive_data);
  return ARCHIVE_OK;
}

static int file_switch(struct archive *a, void *client_data1, void *client_data2) {
  file_close2(a, client_data1);
  return file_open(a, client_data2);
}

int append_archive(struct archive *a, const char *filename) {
  struct archive_data *archive_data = malloc(sizeof(struct archive_data));
  if (!archive_data) return ARCHIVE_FATAL;
  if (archive_data) {
    archive_data->fd = -1; archive_data->buffer = NULL;
    archive_data->filename = malloc(strlen(filename) + 1);
    if (!archive_data->filename) { free(archive_data); return ARCHIVE_FATAL; }
    strcpy(archive_data->filename, filename);
    if (archive_read_append_callback_data(a, archive_data) != ARCHIVE_OK) {
      free(archive_data->filename);
      free(archive_data);
      return ARCHIVE_FATAL;
    }
  }
  
  return ARCHIVE_OK;
}

struct archive *open_archive(const char *filename) {
  struct archive *a = archive_read_new();
  if (!a)
    return NULL;
  
  archive_read_support_filter_all(a);
  archive_read_support_format_all(a);
  
  archive_read_set_passphrase_callback(a, NULL, file_passphrase);
  archive_read_set_open_callback(a, file_open);
  archive_read_set_read_callback(a, file_read);
  archive_read_set_skip_callback(a, file_skip);
  archive_read_set_close_callback(a, file_close);
  archive_read_set_switch_callback(a, file_switch);
  archive_read_set_seek_callback(a, file_seek);
  
  // Get path and name of filename
  int type = 0;
  
  char *p = strrchr(filename, '/');
  if (!p)
    p = strrchr(filename, ':');
  if (p) {
    char *q = strrchr(p + 1, '.');
    if (q) {
      char path[MAX_PATH_LENGTH];
      char name[MAX_NAME_LENGTH];
      char new_path[MAX_PATH_LENGTH];
      char format[24];
      int part_format = 0;
      
      strncpy(path, filename, p - filename + 1);
      path[p - filename + 1] = '\0';
      
      strncpy(name, p + 1, q - (p + 1));
      name[q - (p + 1)] = '\0';
      
      // Check for multi volume rar
      if (strcasecmp(q, ".rar") == 0) {
        // Check for .partXXXX.rar archives
        q = strrchr(name, '.');
        if (q) {
          if (strncasecmp(q + 1, "part", 4) == 0) {
            name[q - name] = '\0';
            
            for (part_format = 0; part_format < 4; part_format++) {
              strcpy(format, "%s%s.part%0Xd.rar");
              format[11] = '1' + part_format;
              snprintf(new_path, MAX_PATH_LENGTH, format, path, name, 1);
              if (checkFileExist(new_path)) {
                type = 1;
                break;
              }
            }
          }
        }
        
        // Check for .rXX archives
        if (type == 0) {
          snprintf(new_path, MAX_PATH_LENGTH, "%s%s.r00", path, name);
          if (checkFileExist(new_path)) {
            strcpy(format, "%s%s.r%02d");
            type = 2;
          }
        }
        
        if (type != 0) {
          int num = 1;
          
          if (type == 2) {
            num = 0; // this type begins with .r00
            
            // Append .rar as first archive
            if (append_archive(a, filename) != ARCHIVE_OK) {
              archive_read_free(a);
              return NULL;
            }
          }
          
          // Append other parts
          while (1) {
            snprintf(new_path, MAX_PATH_LENGTH, format, path, name, num);
            if (!checkFileExist(new_path))
              break;
            
            if (append_archive(a, new_path) != ARCHIVE_OK) {
              archive_read_free(a);
              return NULL;
            }
            
            num++;
          }
        }
      }
    }
  }
  
  // Single volume
  if (type == 0) {
    if (append_archive(a, filename) != ARCHIVE_OK) {
      archive_read_free(a);
      return NULL;
    }
  }
  
  // Open archive
  if (archive_read_open1(a)) {
    archive_read_free(a);
    return NULL;
  }
  
  return a;
}

typedef struct ArchiveFileNode {
  struct ArchiveFileNode *child;
  struct ArchiveFileNode *next;
  char *name;
  SceIoStat stat;
} ArchiveFileNode;

static ArchiveFileNode *archive_root = NULL;

char *serializePathName(char *name, char **p) {
  if (!p)
    return name;
  
  if (*p) {
    **p = '/'; // restore
    name = *p + 1;
  }
  
  *p = strchr(name, '/');
  if (*p)
    **p = '\0';
  
  return name;
}

ArchiveFileNode *createArchiveNode(const char *name, SceIoStat *stat) {
  ArchiveFileNode *node = malloc(sizeof(ArchiveFileNode));
  if (!node)
    return NULL;
  
  memset(node, 0, sizeof(ArchiveFileNode));

  node->name = malloc(strlen(name) + 1);
  if (!node->name) {
    free(node);
    return NULL;
  }
  
  strcpy(node->name, name);
  
  node->child = NULL;
  node->next = NULL;
  
  memcpy(&node->stat, stat, sizeof(SceIoStat));
  
  return node;
}

ArchiveFileNode *_findArchiveNode(ArchiveFileNode *parent, char *name, ArchiveFileNode **parent_out,
                                  ArchiveFileNode **prev_out, char **name_out, char **p_out) {
  char *p = NULL;
  ArchiveFileNode *prev = NULL;

  // Remove trailing slash
  removeEndSlash(name);
  
  // Serialize path name
  name = serializePathName(name, &p);
  
  // Root
  if (name[0] == '\0')
    return parent;
  
  // Traverse
  ArchiveFileNode *curr = parent->child;
  while (curr) {
    // Found name
    if (strcasecmp(curr->name, name) == 0) {
      // Found node
      if (!p)
        return curr;
      
      // Is folder
      if (SCE_S_ISDIR(curr->stat.st_mode)) {
        // Serialize path name
        name = serializePathName(name, &p);
        
        // Get child entry of this directory
        parent = curr;
        curr = curr->child;
        continue;
      }
    }
    
    // Get next entry in this directory
    prev = curr;
    curr = curr->next;
  }
  
  // Out
  if (parent_out)
    *parent_out = parent;
  if (prev_out)
    *prev_out = prev;
  if (name_out)
    *name_out = name;
  if (p_out)
    *p_out = p;
  
  return NULL;
}

ArchiveFileNode *findArchiveNode(const char *path) {
  char name[MAX_PATH_LENGTH];
  strcpy(name, path);
  return _findArchiveNode(archive_root, name, NULL, NULL, NULL, NULL);
}

int addArchiveNodeRecursive(ArchiveFileNode *parent, char *name, SceIoStat *stat) {  
  char *p = NULL;
  ArchiveFileNode *prev = NULL;
  
  if (!parent)
    return VITASHELL_ERROR_ILLEGAL_ADDR;
  
  ArchiveFileNode *res = _findArchiveNode(parent, name, &parent, &prev, &name, &p);
  
  // Already exist
  if (res) {
    memcpy(&res->stat, stat, sizeof(SceIoStat));
    return 0;
  }
  
  // Create new node
  SceIoStat node_stat;
  memcpy(&node_stat, stat, sizeof(SceIoStat));
  node_stat.st_mode = SCE_S_IFDIR;
  node_stat.st_size = 0;
  
  ArchiveFileNode *node = createArchiveNode(name, p ? &node_stat : stat);  
  if (!parent->child) { // First child
    parent->child = node;
  } else {              // Neighbour
    prev->next = node;
  }
  
  // Recursion
  if (p)
    addArchiveNodeRecursive(node, p + 1, stat);
  
  return 0;
}

void addArchiveNode(const char *path, SceIoStat *stat) {  
  char name[MAX_PATH_LENGTH];
  strcpy(name, path);
  addArchiveNodeRecursive(archive_root, name, stat);
}

void freeArchiveNodes(ArchiveFileNode *curr) {
  // Traverse
  while (curr) {
    // Enter directory
    if (SCE_S_ISDIR(curr->stat.st_mode)) {
      // Traverse child entry of this directory
      freeArchiveNodes(curr->child);
    }
    
    // Get next entry in this directory
    ArchiveFileNode *next = curr->next;
    free(curr->name);
    free(curr);
    curr = next;
  }
}

int checkForUnsafeImportsBounded(const Elf32_Ehdr *ehdr, const Elf32_Phdr *phdr, const void *data, size_t size);
static int readArchiveExact(struct archive *ar, void *data, size_t size) {
  size_t got=0;
  while(got<size) {
    ssize_t n=archive_read_data(ar,(char *)data+got,size-got);
    if(n<=0) return -1;
    got+=(size_t)n;
  }
  return 0;
}
static int rangeValid(uint64_t offset,uint64_t length,uint64_t size) {
  return offset<=size && length<=size-offset;
}
static uint64_t readU64(const void *p) { uint64_t v; memcpy(&v,p,sizeof(v)); return v; }
static int inspectSelf(const unsigned char *buf,size_t size) {
  if(size<0x88) return -1;
  uint64_t elf=readU64(buf+0x40), ph=readU64(buf+0x48), si=readU64(buf+0x58);
  uint64_t auth=readU64(buf+0x80);
  if(!rangeValid(elf,sizeof(Elf32_Ehdr),size)) return -1;
  Elf32_Ehdr eh; memcpy(&eh,buf+elf,sizeof(eh));
  if(memcmp(eh.e_ident,"\x7f""ELF",4)||!eh.e_phnum||eh.e_phnum>128) return -1;
  if(!rangeValid(ph,(uint64_t)eh.e_phnum*sizeof(Elf32_Phdr),size) ||
     !rangeValid(si,(uint64_t)eh.e_phnum*sizeof(segment_info),size)) return -1;
  unsigned idx=eh.e_entry>>30;
  if(idx>=eh.e_phnum) return -1;
  Elf32_Phdr p; segment_info s;
  memcpy(&p,buf+ph+idx*sizeof(p),sizeof(p)); memcpy(&s,buf+si+idx*sizeof(s),sizeof(s));
  if(!rangeValid(s.offset,s.length,size)||!p.p_filesz||p.p_filesz>64*1024*1024) return -1;
  if(s.encryption==1) return 2; // Cannot inspect encrypted imports; never label them safe.
  int result=-1;
  if(s.compression==1) {
    if(s.length<p.p_filesz) return -1;
    result=checkForUnsafeImportsBounded(&eh,&p,buf+s.offset,p.p_filesz);
  } else if(s.compression==2) {
    unsigned char *decoded=malloc(p.p_filesz);
    if(!decoded) return -1;
    uLongf count=p.p_filesz;
    if(uncompress(decoded,&count,buf+s.offset,s.length)==Z_OK && count==p.p_filesz)
      result=checkForUnsafeImportsBounded(&eh,&p,decoded,count);
    free(decoded);
  }
  if(result==0 && auth!=0x2F00000000000002ULL) result=1;
  return result;
}
int archiveCheckFilesForUnsafeFself() {
  struct archive *ar=open_archive(archive_file);
  if(!ar) return -1;
  int result=0;
  for(;;) {
    struct archive_entry *e;
    int status=archive_read_next_header(ar,&e);
    if(status==ARCHIVE_EOF) break;
    if(status!=ARCHIVE_OK) { result=-1; break; }
    if(archive_entry_filetype(e)!=AE_IFREG) continue;
    int64_t size=archive_entry_size(e);
    if(size<0) {result=-1;break;}
    if(size<4) continue;
    uint32_t magic;
    if(readArchiveExact(ar,&magic,sizeof(magic))<0) {result=-1;break;}
    if(magic!=0x00454353) continue;
    if(size>64*1024*1024 || size<0x88) {result=-1;break;}
    unsigned char *buf=malloc(size);
    if(!buf) {result=-1;break;}
    memcpy(buf,&magic,4);
    int r=readArchiveExact(ar,buf+4,size-4)<0?-1:inspectSelf(buf,size);
    free(buf);
    if(r<0) {result=-1;break;}
    if(r>result) result=r;
  }
  archive_read_free(ar);
  return result;
}

int fileListGetArchiveEntries(FileList *list, const char *path, int sort) {
  if (is_psarc)
    return fileListGetPsarcEntries(list, path, sort);
  
  int res;

  if (!list)
    return VITASHELL_ERROR_ILLEGAL_ADDR;

  FileListEntry *entry = malloc(sizeof(FileListEntry));
  if (entry) {
    entry->name_length = strlen(DIR_UP);
    entry->name = malloc(entry->name_length + 1);
    strcpy(entry->name, DIR_UP);
    entry->is_folder = 1;
    entry->is_symlink = 0;
    entry->type = FILE_TYPE_UNKNOWN;
    fileListAddEntry(list, entry, sort);
  }
  
  // Traverse
  ArchiveFileNode *curr = findArchiveNode(path + archive_path_start);
  if (curr)
    curr = curr->child;
  while (curr) {
    FileListEntry *entry = malloc(sizeof(FileListEntry));
    if (entry) {
      entry->is_symlink = 0;
      entry->is_folder = SCE_S_ISDIR(curr->stat.st_mode);
      if (entry->is_folder) {
        entry->name_length = strlen(curr->name) + 1;
        entry->name = malloc(entry->name_length + 1);
        strcpy(entry->name, curr->name);
        addEndSlash(entry->name);
        entry->type = FILE_TYPE_UNKNOWN;
        list->folders++;
      } else {
        entry->name_length = strlen(curr->name);
        entry->name = malloc(entry->name_length + 1);
        strcpy(entry->name, curr->name);
        entry->type = getFileType(entry->name);
        list->files++;
      }

      entry->size = curr->stat.st_size;
      
      memcpy(&entry->ctime, (SceDateTime *)&curr->stat.st_ctime, sizeof(SceDateTime));
      memcpy(&entry->mtime, (SceDateTime *)&curr->stat.st_mtime, sizeof(SceDateTime));
      memcpy(&entry->atime, (SceDateTime *)&curr->stat.st_atime, sizeof(SceDateTime));
      
      fileListAddEntry(list, entry, sort);
    }
    
    // Get next entry in this directory
    curr = curr->next;
  }

  return 0;
}

int getArchivePathInfo(const char *path, uint64_t *size, uint32_t *folders,
                       uint32_t *files, int (* handler)(const char *path)) {
  if (is_psarc)
    return getPsarcPathInfo(path, size, folders, files, handler);
  
  SceIoStat stat;
  memset(&stat, 0, sizeof(SceIoStat));

  int res = archiveFileGetstat(path, &stat);
  if (res < 0)
    return res;
  
  if (SCE_S_ISDIR(stat.st_mode)) {
    FileList list;
    memset(&list, 0, sizeof(FileList));
    fileListGetArchiveEntries(&list, path, SORT_NONE);

    FileListEntry *entry = list.head->next; // Ignore ..

    int i;
    for (i = 0; i < list.length - 1; i++, entry = entry->next) {
      char *new_path = malloc(strlen(path) + strlen(entry->name) + 2);
      snprintf(new_path, MAX_PATH_LENGTH, "%s%s", path, entry->name);
      
      if (handler && handler(new_path)) {
        free(new_path);
        continue;
      }
      
      if (entry->is_folder) {
        int ret = getArchivePathInfo(new_path, size, folders, files, handler);
        if (ret <= 0) {
          free(new_path);
          fileListEmpty(&list);
          return ret;
        }
      } else {
        if (size)
          (*size) += entry->size;

        if (files)
          (*files)++;
      }

      free(new_path);
    }

    if (folders)
      (*folders)++;

    fileListEmpty(&list);
  } else {
    if (handler && handler(path))
      return 1;
    
    if (size)
      (*size) += stat.st_size;

    if (files)
      (*files)++;
  }

  return 1;
}

/* VPK-only fast path. The generic archive browser retains its old API. */
static int vpkMakeDirectory(const char *path) {
  int res = sceIoMkdir(path, 0777);
  if (res == SCE_ERROR_ERRNO_EEXIST) {
    SceIoStat st;
    res = sceIoGetstat(path, &st);
    if (res >= 0 && !SCE_S_ISDIR(st.st_mode)) return -1;
  }
  return res;
}

static struct archive *openVpkReader(const char *file) {
  struct archive *ar = archive_read_new();
  if (!ar) return NULL;
  archive_read_support_filter_none(ar);
  archive_read_support_format_zip(ar);
  archive_read_set_open_callback(ar, file_open);
  archive_read_set_read_callback(ar, file_read);
  archive_read_set_skip_callback(ar, file_skip);
  archive_read_set_seek_callback(ar, file_seek);
  archive_read_set_close_callback(ar, file_close);
  if (append_archive(ar, file) != ARCHIVE_OK || archive_read_open1(ar) != ARCHIVE_OK) {
    archive_read_free(ar); return NULL;
  }
  return ar;
}
typedef struct {
  SceUID ready, done, thread, fd;
  const void *data;
  int size, result;
} VpkWriter;
static int vpkWriterThread(SceSize argc, void *args) {
  VpkWriter *w=*(VpkWriter **)args;
  for(;;) {
    sceKernelWaitSema(w->ready,1,NULL);
    if(w->size==0) break;
    w->result=writeAll(w->fd,w->data,w->size);
    sceKernelSignalSema(w->done,1);
  }
  return 0;
}
static int vpkWriterStart(VpkWriter *w) {
  w->ready=w->done=w->thread=-1;
  w->ready=sceKernelCreateSema("vpk_write_ready",0,0,1,NULL);
  w->done=sceKernelCreateSema("vpk_write_done",0,1,1,NULL);
  if(w->ready<0||w->done<0) goto fail;
  w->thread=sceKernelCreateThread("vpk_writer",vpkWriterThread,0x70,0x10000,0,0,NULL);
  if(w->thread<0 || sceKernelStartThread(w->thread,sizeof(w),&w)<0) goto fail;
  return 1;
fail:
  if(w->thread>=0) sceKernelDeleteThread(w->thread);
  if(w->ready>=0) sceKernelDeleteSema(w->ready);
  if(w->done>=0) sceKernelDeleteSema(w->done);
  w->thread=-1; return 0;
}
static int vpkWriterDrain(VpkWriter *w) {
  sceKernelWaitSema(w->done,1,NULL);
  int r=w->result;
  sceKernelSignalSema(w->done,1);
  return r;
}
static void vpkWriterStop(VpkWriter *w) {
  if(w->thread<0) return;
  vpkWriterDrain(w);
  w->size=0; sceKernelSignalSema(w->ready,1);
  sceKernelWaitThreadEnd(w->thread,NULL,NULL); sceKernelDeleteThread(w->thread);
  sceKernelDeleteSema(w->ready); sceKernelDeleteSema(w->done);
}
int extractVpkSequential(const char *file, const char *dst, FileProcessParam *param) {
  struct archive *ar = openVpkReader(file);
  if (!ar) return -1;
  const int chunk = 512 * 1024;
  void *buf = memalign(4096, chunk), *other=memalign(4096,chunk);
  VpkWriter writer={0}; writer.thread=-1;
  int async=buf&&other&&vpkWriterStart(&writer);
  int result = -1;
  if (!buf || vpkMakeDirectory(dst) < 0) goto done;
  for (;;) {
    struct archive_entry *entry;
    if (param && param->cancelHandler && param->cancelHandler()) { result = 0; break; }
    int status = archive_read_next_header(ar, &entry);
    if (status == ARCHIVE_EOF) { result = 1; break; }
    if (status != ARCHIVE_OK) break;
    const char *name = archive_entry_pathname(entry);
    if (!name) break;
    while (name[0] == '.' && name[1] == '/') name += 2;
    if (!*name && archive_entry_filetype(entry) == AE_IFDIR) continue;
    if (!*name || *name == '/' || strchr(name, '\\') || strchr(name, ':')) break;
    if (archive_entry_symlink(entry) || archive_entry_hardlink(entry)) break;
    int kind = archive_entry_filetype(entry);
    if (kind != AE_IFREG && kind != AE_IFDIR) break;
    char path[MAX_PATH_LENGTH];
    int count = snprintf(path, sizeof(path), "%s/%s", dst, name);
    if (count < 0 || count >= sizeof(path)) break;
    size_t len = strlen(path);
    if (len && path[len-1] == '/') path[--len] = '\0';
    char *part = path + strlen(dst) + 1;
    int bad = 0;
    for (char *p = part;; ++p) {
      if (*p == '/' || *p == '\0') {
        size_t n = p - part;
        if (!n || (n == 1 && part[0] == '.') || (n == 2 && part[0] == '.' && part[1] == '.')) { bad = 1; break; }
        if (!*p) break;
        *p = '\0'; int r = vpkMakeDirectory(path); *p = '/';
        if (r < 0) { bad = 1; break; }
        part = p + 1;
      }
    }
    if (bad) break;
    if (kind == AE_IFDIR) {
      if (vpkMakeDirectory(path) < 0) break;
      if (param && param->value) *param->value += DIRECTORY_SIZE;
    } else {
      SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0777);
      if (fd < 0) { result = fd; break; }
      int ok = 1;
      uint64_t total = 0;
      for (;;) {
        int n = archive_read_data(ar, buf, chunk);
        if (n < 0) { ok = 0; break; }
        if (!n) break;
        if(async) {
          sceKernelWaitSema(writer.done,1,NULL);
          if(writer.result<0) {sceKernelSignalSema(writer.done,1);ok=0;break;}
          writer.fd=fd;writer.data=buf;writer.size=n;
          sceKernelSignalSema(writer.ready,1);
          void *tmp=buf;buf=other;other=tmp;
        } else if (writeAll(fd, buf, n) != n) { ok = 0; break; }
        total += n;
        if (param && param->value) *param->value += n;
        if (param && param->SetProgress) param->SetProgress(param->value ? *param->value : 0, param->max);
        if (param && param->cancelHandler && param->cancelHandler()) { result = 0; ok = 0; break; }
      }
      if(async && vpkWriterDrain(&writer)<0) ok=0;
      if (archive_entry_size(entry) < 0 || total != (uint64_t)archive_entry_size(entry)) ok = 0;
      if (sceIoClose(fd) < 0) ok = 0;
      if (!ok) { sceIoRemove(path); break; }
    }
    if (param && param->SetProgress) param->SetProgress(param->value ? *param->value : 0, param->max);
  }
done:
  vpkWriterStop(&writer);
  free(other); free(buf);
  if (archive_read_free(ar) != ARCHIVE_OK && result > 0) result = -1;
  return result;
}

int extractArchiveFile(const char *src_path, const char *dst_path, FileProcessParam *param) {
  SceUID fdsrc = archiveFileOpen(src_path, SCE_O_RDONLY, 0);
  if (fdsrc < 0)
    return fdsrc;

  SceUID fddst = sceIoOpen(dst_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  if (fddst < 0) {
    archiveFileClose(fdsrc);
    return fddst;
  }

  void *buf = memalign(4096, TRANSFER_SIZE);
  if (!buf) { sceIoClose(fddst); archiveFileClose(fdsrc); sceIoRemove(dst_path); return VITASHELL_ERROR_INTERNAL; }

  while (1) {
    int read = archiveFileRead(fdsrc, buf, TRANSFER_SIZE);

    if (read < 0) {
      free(buf);

      sceIoClose(fddst);
      archiveFileClose(fdsrc);

      sceIoRemove(dst_path);

      return read;
    }

    if (read == 0)
      break;

    int written = writeAll(fddst, buf, read);

    if (written < 0) {
      free(buf);

      sceIoClose(fddst);
      archiveFileClose(fdsrc);

      sceIoRemove(dst_path);

      return written;
    }

    if (param) {
      if (param->value)
        (*param->value) += read;

      if (param->SetProgress)
        param->SetProgress(param->value ? *param->value : 0, param->max);

      if (param->cancelHandler && param->cancelHandler()) {
        free(buf);

        sceIoClose(fddst);
        archiveFileClose(fdsrc);

        sceIoRemove(dst_path);

        return 0;
      }
    }
  }

  free(buf);

  sceIoClose(fddst);
  archiveFileClose(fdsrc);

  return 1;
}

int extractArchivePath(const char *src_path, const char *dst_path, FileProcessParam *param) {
  if (is_psarc)
    return extractPsarcPath(src_path, dst_path, param);
  
  SceIoStat stat;
  memset(&stat, 0, sizeof(SceIoStat));

  int res = archiveFileGetstat(src_path, &stat);
  if (res < 0)
    return res;
  
  if (SCE_S_ISDIR(stat.st_mode)) {
    FileList list;
    memset(&list, 0, sizeof(FileList));
    fileListGetArchiveEntries(&list, src_path, SORT_NONE);

    int ret = sceIoMkdir(dst_path, 0777);
    if (ret < 0 && ret != SCE_ERROR_ERRNO_EEXIST) {
      fileListEmpty(&list);
      return ret;
    }

    if (param) {
      if (param->value)
        (*param->value) += DIRECTORY_SIZE;

      if (param->SetProgress)
        param->SetProgress(param->value ? *param->value : 0, param->max);
      
      if (param->cancelHandler && param->cancelHandler()) {
        fileListEmpty(&list);
        return 0;
      }
    }

    FileListEntry *entry = list.head->next; // Ignore ..

    int i;
    for (i = 0; i < list.length - 1; i++, entry = entry->next) {
      char *new_src_path = malloc(strlen(src_path) + strlen(entry->name) + 2);
      snprintf(new_src_path, MAX_PATH_LENGTH, "%s%s", src_path, entry->name);

      char *new_dst_path = malloc(strlen(dst_path) + strlen(entry->name) + 2);
      snprintf(new_dst_path, MAX_PATH_LENGTH, "%s%s", dst_path, entry->name);

      int ret = 0;
      
      if (entry->is_folder) {
        ret = extractArchivePath(new_src_path, new_dst_path, param);
      } else {
        ret = extractArchiveFile(new_src_path, new_dst_path, param);
      }
        
      free(new_dst_path);
      free(new_src_path);

      if (ret <= 0) {
        fileListEmpty(&list);
        return ret;
      }
    }

    fileListEmpty(&list);
  } else {
    return extractArchiveFile(src_path, dst_path, param);
  }

  return 1;
}

int archiveFileGetstat(const char *file, SceIoStat *stat) {
  if (is_psarc)
    return psarcFileGetstat(file, stat);
    
  ArchiveFileNode *node = findArchiveNode(file + archive_path_start);
  if (!node)
    return VITASHELL_ERROR_ILLEGAL_ADDR;
  
  if (stat)
    memcpy(stat, &node->stat, sizeof(SceIoStat));
  
  return 0;
}

int archiveFileOpen(const char *file, int flags, SceMode mode) {
  if (is_psarc)
    return psarcFileOpen(file, flags, mode);
    
  // A file is already open
  if (archive_fd)
    return -1;

  // Open archive file
  archive_fd = open_archive(archive_file);
  if (!archive_fd)
    return -1;

  // Traverse
  while (1) {
    struct archive_entry *archive_entry;
    int res = archive_read_next_header(archive_fd, &archive_entry);
    if (res == ARCHIVE_EOF)
      break;
    
    if (res != ARCHIVE_OK) {
      archive_read_free(archive_fd);
      archive_fd = NULL;
      return -1;
    }
    
    // Compare pathname
    const char *name = archive_entry_pathname(archive_entry);
    if (strcasecmp(name, file + archive_path_start) == 0) {
      return ARCHIVE_FD;
    }
  }

  archive_read_free(archive_fd);
  archive_fd = NULL;

  return -1;
}

int archiveFileRead(SceUID fd, void *data, SceSize size) {
  if (is_psarc)
    return psarcFileRead(fd, data, size);
  
  if (!archive_fd || fd != ARCHIVE_FD)
    return -1;

  return archive_read_data(archive_fd, data, size);
}

int archiveFileClose(SceUID fd) {
  if (is_psarc)
    return psarcFileClose(fd);
  
  if (!archive_fd || fd != ARCHIVE_FD)
    return -1;

  archive_read_free(archive_fd);
  archive_fd = NULL;

  return 0;
}

int ReadArchiveFile(const char *file, void *buf, int size) {
  SceUID fd = archiveFileOpen(file, SCE_O_RDONLY, 0);
  if (fd < 0)
    return fd;

  int total=0;
  while(total<size) {int n=archiveFileRead(fd,(char *)buf+total,size-total);if(n<0){archiveFileClose(fd);return n;}if(!n)break;total+=n;}
  archiveFileClose(fd);
  return total;
}

int archiveNeedPassword() {
  return need_password;
}

void archiveClearPassword() {
  memset(password, 0, sizeof(password));
}

void archiveSetPassword(char *string) {
  strncpy(password, string, sizeof(password) - 1);
  password[sizeof(password) - 1] = '\0';
}

int archiveClose() {
  if (is_psarc)
    return psarcClose();
  
  freeArchiveNodes(archive_root);
  archive_root = NULL;
  return 0;
}

SceMode convert_stat_mode(mode_t mode) {
  SceMode sce_mode = 0;
  if (mode & S_IFDIR)
    sce_mode |= SCE_S_IFDIR;
  if (mode & S_IFREG)
    sce_mode |= SCE_S_IFREG;
  return sce_mode;
}

int archiveOpen(const char *file) {
  // Read magic
  uint32_t magic;
  int read = ReadFile(file, &magic, sizeof(uint32_t));
  if (read != sizeof(uint32_t)) return read < 0 ? read : -1;
  
  // PSARC file
  is_psarc = 0;
  if (magic == 0x52415350) {
    is_psarc = 1;
    return psarcOpen(file);
  }
  
  // Start position of the archive path
  archive_path_start = strlen(file) + 1;
  strcpy(archive_file, file);

  // Open archive file
  struct archive *archive = open_archive(file);
  if (!archive)
    return -1;
  
  // Need password?
  need_password = 0;
  if (archive_read_has_encrypted_entries(archive) == 1)
    need_password = 1;
  
  // Create archive root
  SceIoStat root_stat;
  memset(&root_stat, 0, sizeof(SceIoStat));
  root_stat.st_mode = SCE_S_IFDIR;
  archive_root = createArchiveNode("/", &root_stat);
  if (!archive_root) { archive_read_free(archive); return VITASHELL_ERROR_NO_MEMORY; }
  
  // Traverse
  while (1) {
    struct archive_entry *archive_entry;
    int res = archive_read_next_header(archive, &archive_entry);
    if (res == ARCHIVE_EOF)
      break;
    
    if (res != ARCHIVE_OK) {
      archive_read_free(archive);
      freeArchiveNodes(archive_root); archive_root=NULL;
      return -1;
    }
    
    // // Need password?
    if (archive_entry_is_encrypted(archive_entry))
      need_password = 1;
      
    // Get entry information
    const char *name = archive_entry_pathname(archive_entry);
    
    // File stat
    SceIoStat stat;
    memset(&stat, 0, sizeof(SceIoStat));
    
    stat.st_mode = convert_stat_mode(archive_entry_mode(archive_entry));
    stat.st_size = archive_entry_size(archive_entry);
    
    SceDateTime time;

    sceRtcSetTime_t(&time, archive_entry_ctime(archive_entry));
    convertLocalTimeToUtc(&stat.st_ctime, &time);
    
    sceRtcSetTime_t(&time, archive_entry_mtime(archive_entry));
    convertLocalTimeToUtc(&stat.st_mtime, &time);
    
    sceRtcSetTime_t(&time, archive_entry_atime(archive_entry));
    convertLocalTimeToUtc(&stat.st_atime, &time);  
    
    // Add node
    addArchiveNode(name, &stat);
  }

  archive_read_free(archive);
  return 0;
}
