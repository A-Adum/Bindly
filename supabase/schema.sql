-- Chatter account profile table.
-- Run this once in the Supabase SQL editor after creating the project.
-- Supabase Auth owns passwords and authentication. public.profiles only contains app-facing
-- identity data and is keyed 1:1 to auth.users.

create table if not exists public.profiles (
  id uuid primary key references auth.users(id) on delete cascade,
  username text not null,
  display_name text,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  constraint profiles_username_format check (username ~ '^[A-Za-z0-9_]{3,20}$')
);

create unique index if not exists profiles_username_lower_unique
  on public.profiles (lower(username));

alter table public.profiles enable row level security;

-- Accounts are private in v1. Community-pack discovery can add a deliberate public-read policy
-- later rather than accidentally exposing account rows now.
drop policy if exists "profiles_select_own" on public.profiles;
create policy "profiles_select_own"
  on public.profiles for select
  to authenticated
  using ((select auth.uid()) = id);

drop policy if exists "profiles_update_own" on public.profiles;
create policy "profiles_update_own"
  on public.profiles for update
  to authenticated
  using ((select auth.uid()) = id)
  with check ((select auth.uid()) = id);

-- A signup can require email verification and therefore return no user session to the desktop
-- client. Creating the profile in an auth.users trigger makes username creation atomic with the
-- auth account instead of requiring an authenticated second request.
create or replace function public.handle_chatter_new_user()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
  requested_username text;
begin
  requested_username := btrim(new.raw_user_meta_data ->> 'username');
  if requested_username is null or requested_username !~ '^[A-Za-z0-9_]{3,20}$' then
    raise exception 'invalid Chatter username';
  end if;

  insert into public.profiles (id, username, display_name)
  values (new.id, requested_username, requested_username);
  return new;
end;
$$;

drop trigger if exists on_chatter_auth_user_created on auth.users;
create trigger on_chatter_auth_user_created
  after insert on auth.users
  for each row execute procedure public.handle_chatter_new_user();

create or replace function public.set_chatter_profile_updated_at()
returns trigger
language plpgsql
set search_path = ''
as $$
begin
  new.updated_at := now();
  return new;
end;
$$;

drop trigger if exists on_chatter_profile_updated on public.profiles;
create trigger on_chatter_profile_updated
  before update on public.profiles
  for each row execute procedure public.set_chatter_profile_updated_at();
